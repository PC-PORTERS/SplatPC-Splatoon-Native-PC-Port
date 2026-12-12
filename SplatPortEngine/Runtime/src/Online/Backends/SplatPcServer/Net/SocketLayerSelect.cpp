#include "Cafe/Nsysnet/SocketAbi.hpp"
#include "Online/Backends/SplatPcServer/Net/SocketLayer.hpp"

#include <algorithm>
#include <chrono>

namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Net {

namespace SelectDetail {

constexpr int WiiIpTtl = 4;
constexpr int DefaultTtl = 64;
constexpr uint32_t GuestOptLinger = 0x80u;

int MapLevel(int WiiLevel) {
    if (WiiLevel == 0xFFFF || WiiLevel == -1) return SOL_SOCKET;
    if (WiiLevel == 6) return IPPROTO_TCP;
    if (WiiLevel == 0) return IPPROTO_IP;
    return WiiLevel;
}

int MapSocketOption(int WiiOpt) {
    switch (WiiOpt) {
    case 0x0001: return SO_DEBUG;
    case 0x0004: return SO_REUSEADDR;
    case 0x0008: return SO_KEEPALIVE;
    case 0x0010: return SO_DONTROUTE;
    case 0x0020: return SO_BROADCAST;
    case 0x0080: return SO_LINGER;
    case 0x0100: return SO_OOBINLINE;
    case 0x1001: return SO_SNDBUF;
    case 0x1002: return SO_RCVBUF;
    case 0x1007: return SO_ERROR;
    case 0x1008: return SO_TYPE;
    default: return WiiOpt;
    }
}

bool IsGuestModeOption(int Level, uint32_t GuestOpt) {
    return Level == SOL_SOCKET && GuestOpt >= 0x1014u && GuestOpt <= 0x1016u;
}

bool GuestModeLengthValid(uint32_t GuestOpt, uint32_t ValLen) {
    return GuestOpt == 0x1016u ? ValLen == 4u : (ValLen == 0u || ValLen == 4u);
}

bool SockOptLengthValid(bool IsLinger, uint32_t ValLen) {
    return ValLen == 4u || (IsLinger && ValLen == 8u);
}

int ResolveSockOpt(int Level, uint32_t GuestOpt, bool IsTtl) {
    if (Level == SOL_SOCKET) return MapSocketOption(static_cast<int>(GuestOpt));
    return IsTtl ? IP_TTL : static_cast<int>(GuestOpt);
}

int GuestTtlValue(bool IsTtl, int Value) {
    return IsTtl && Value == 0 ? DefaultTtl : Value;
}
} // namespace SelectDetail

int SocketLayer::SetSockOpt(uint32_t Fd, int GuestLevel, uint32_t GuestOpt, uint32_t Word0, uint32_t Word1,
                            uint32_t ValLen, uint32_t& OutGuestErr) {
    const int Level = SelectDetail::MapLevel(GuestLevel);

    std::lock_guard Lock(Mutex);
    Slot* Entry = FindLocked(Fd);
    if (!Entry) return Fail(SocketErr::BadFd, OutGuestErr);

    // 0x1014 / 0x1015 / 0x1016 switch the descriptor to blocking or non-blocking mode.
    if (SelectDetail::IsGuestModeOption(Level, GuestOpt)) {
        const bool BadLength = !SelectDetail::GuestModeLengthValid(GuestOpt, ValLen);
        if (BadLength) return Fail(SocketErr::Invalid, OutGuestErr);

        Entry->Nonblocking = GuestOpt == 0x1014u || (GuestOpt == 0x1016u && Word0 != 0u);
        OutGuestErr = SocketErr::Ok;
        return 0;
    }

    const bool IsLinger = Level == SOL_SOCKET && GuestOpt == SelectDetail::GuestOptLinger;
    if (!SelectDetail::SockOptLengthValid(IsLinger, ValLen)) return Fail(SocketErr::Invalid, OutGuestErr);

    const bool IsTtl = Level == IPPROTO_IP && GuestOpt == static_cast<uint32_t>(SelectDetail::WiiIpTtl);
    const int Option = SelectDetail::ResolveSockOpt(Level, GuestOpt, IsTtl);
    int Value = static_cast<int>(Word0);

    // PIA restores the TTL after low-TTL NAT probes with 0 (the Wii U default); hosts reject that value.
    Value = SelectDetail::GuestTtlValue(IsTtl, Value);

    if (IsLinger) {
        if (Word1 > 65535u) return Fail(SocketErr::Invalid, OutGuestErr);

        linger Linger{};
        Linger.l_onoff = Value != 0;
        Linger.l_linger = static_cast<decltype(Linger.l_linger)>(Word1);
        return Finish(
            ::setsockopt(Entry->Handle, Level, Option, reinterpret_cast<const char*>(&Linger), sizeof(Linger)),
            OutGuestErr);
    }

    return Finish(::setsockopt(Entry->Handle, Level, Option, reinterpret_cast<const char*>(&Value), sizeof(Value)),
                  OutGuestErr);
}

bool SocketLayer::SnapshotGenerations(int Nfds, uint32_t All, uint64_t* Generations) {
    for (int I = 0; Nfds > I; ++I) {
        if (!(All & (1u << I))) continue;
        const Slot* Entry = FindLocked(static_cast<uint32_t>(I));
        if (!Entry) return false;
        Generations[I] = Entry->Generation;
    }
    return true;
}

int SocketLayer::CollectHostReady(int Nfds, uint32_t Read, uint32_t Write, uint32_t Except, uint32_t All,
                                  uint32_t& ReadOut, uint32_t& WriteOut, uint32_t& ExceptOut, fd_set& ReadSet,
                                  fd_set& WriteSet, fd_set& ExceptSet) {
    int Added = 0;
    for (int I = 0; Nfds > I; ++I) {
        if (!(All & (1u << I))) continue;
        const HostSocket Handle = Slots[I].Handle;
        if (FD_ISSET(Handle, &ReadSet) && !(ReadOut & (1u << I))) {
            ReadOut |= 1u << I;
            ++Added;
        }
        if (FD_ISSET(Handle, &WriteSet)) {
            WriteOut |= 1u << I;
            ++Added;
        }
        if (FD_ISSET(Handle, &ExceptSet)) {
            ExceptOut |= 1u << I;
            ++Added;
        }
    }
    return Added;
}

bool SocketLayer::FillFdSets(int Nfds, uint32_t Read, uint32_t Write, uint32_t Except, uint32_t All,
                             const uint64_t* Generations, uint32_t& ReadOut, fd_set& ReadSet, fd_set& WriteSet,
                             fd_set& ExceptSet, int& Rc, int& MaxHost) {
    for (int I = 0; Nfds > I; ++I) {
        if (!(All & (1u << I))) continue;
        const Slot* Entry = FindLocked(static_cast<uint32_t>(I));
        if (!Entry || Entry->Generation != Generations[I]) return false;
        if ((Read & (1u << I)) && !Entry->Inbox.empty()) {
            ReadOut |= 1u << I;
            ++Rc;
        }
#if !defined(_WIN32)
        if (Entry->Handle >= FD_SETSIZE) return false;
        MaxHost = std::max(MaxHost, static_cast<int>(Entry->Handle));
#endif
        if (Read & (1u << I)) FD_SET(Entry->Handle, &ReadSet);
        if (Write & (1u << I)) FD_SET(Entry->Handle, &WriteSet);
        if (Except & (1u << I)) FD_SET(Entry->Handle, &ExceptSet);
    }
    return true;
}

int SocketLayer::PollReady(int Nfds, uint32_t Read, uint32_t Write, uint32_t Except, uint32_t All,
                           const uint64_t* Generations, uint32_t& ReadOut, uint32_t& WriteOut, uint32_t& ExceptOut,
                           int& OutHostRc) {
    fd_set ReadSet;
    fd_set WriteSet;
    fd_set ExceptSet;
    FD_ZERO(&ReadSet);
    FD_ZERO(&WriteSet);
    FD_ZERO(&ExceptSet);

    int Rc = 0;
    int MaxHost = -1;
    if (!FillFdSets(Nfds, Read, Write, Except, All, Generations, ReadOut, ReadSet, WriteSet, ExceptSet, Rc, MaxHost))
        return -1;

    if (All) {
        timeval Zero{};
        const int HostRc = ::select(MaxHost + 1, Read ? &ReadSet : nullptr, Write ? &WriteSet : nullptr,
                                    Except ? &ExceptSet : nullptr, &Zero);
        if (0 > HostRc) {
            OutHostRc = HostRc;
            return -2;
        }
        if (HostRc > 0)
            Rc += CollectHostReady(Nfds, Read, Write, Except, All, ReadOut, WriteOut, ExceptOut, ReadSet, WriteSet,
                                   ExceptSet);
    }
    return Rc;
}

bool SocketLayer::InboxChanged(int Nfds, uint32_t Read, uint32_t All, const uint64_t* Generations) {
    for (int I = 0; Nfds > I; ++I) {
        if (!(All & (1u << I))) continue;
        const Slot* Entry = FindLocked(static_cast<uint32_t>(I));
        if (!Entry || Entry->Generation != Generations[I]) return true;
        if ((Read & (1u << I)) && !Entry->Inbox.empty()) return true;
    }
    return false;
}

int SocketLayer::Select(int Nfds, uint32_t& ReadBits, uint32_t& WriteBits, uint32_t& ExceptBits, int64_t TimeoutUs,
                        uint32_t& OutGuestErr) {
    if (0 > Nfds || Nfds > SlotCount) return Fail(SocketErr::Invalid, OutGuestErr);

    const uint32_t Mask = Nfds == SlotCount ? ~0u : ((1u << Nfds) - 1u);
    const uint32_t Read = ReadBits & Mask;
    const uint32_t Write = WriteBits & Mask;
    const uint32_t Except = ExceptBits & Mask;
    const uint32_t All = Read | Write | Except;

    uint64_t Generations[SlotCount]{};
    std::unique_lock Lock(Mutex);
    if (!SnapshotGenerations(Nfds, All, Generations)) return Fail(SocketErr::BadFd, OutGuestErr);

    const auto Started = std::chrono::steady_clock::now();
    while (true) {
        uint32_t ReadOut = 0, WriteOut = 0, ExceptOut = 0;
        int HostRc = 0;
        const int Rc = PollReady(Nfds, Read, Write, Except, All, Generations, ReadOut, WriteOut, ExceptOut, HostRc);
        if (Rc == -2) return Finish(HostRc, OutGuestErr);
        if (0 > Rc) return Fail(SocketErr::BadFd, OutGuestErr);
        const auto Elapsed =
            std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - Started).count();
        const bool Expired = TimeoutUs >= 0 && Elapsed >= TimeoutUs;
        if (Rc > 0 || Expired || (!All && 0 > TimeoutUs)) {
            ReadBits = ReadOut;
            WriteBits = WriteOut;
            ExceptBits = ExceptOut;
            return Finish(Rc, OutGuestErr);
        }
        InboxCv.wait_for(Lock, std::chrono::milliseconds(1),
                         [&] { return InboxChanged(Nfds, Read, All, Generations); });
    }
}

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Net
