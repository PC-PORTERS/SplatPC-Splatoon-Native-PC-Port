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

} // namespace SelectDetail

int SocketLayer::SetSockOpt(uint32_t Fd, int GuestLevel, uint32_t GuestOpt, uint32_t Word0, uint32_t Word1,
                            uint32_t ValLen, uint32_t& OutGuestErr) {
    const int Level = SelectDetail::MapLevel(GuestLevel);

    std::lock_guard Lock(Mutex);
    Slot* Entry = FindLocked(Fd);
    if (!Entry) return Fail(SocketErr::BadFd, OutGuestErr);

    // 0x1014 / 0x1015 / 0x1016 switch the descriptor to blocking or non-blocking mode.
    if (Level == SOL_SOCKET && GuestOpt >= 0x1014u && GuestOpt <= 0x1016u) {
        const bool BadLength = GuestOpt == 0x1016u ? ValLen != 4u : (ValLen != 0u && ValLen != 4u);
        if (BadLength) return Fail(SocketErr::Invalid, OutGuestErr);

        Entry->Nonblocking = GuestOpt == 0x1014u || (GuestOpt == 0x1016u && Word0 != 0u);
        OutGuestErr = SocketErr::Ok;
        return 0;
    }

    const bool IsLinger = Level == SOL_SOCKET && GuestOpt == SelectDetail::GuestOptLinger;
    if (ValLen != 4u && !(IsLinger && ValLen == 8u)) return Fail(SocketErr::Invalid, OutGuestErr);

    const bool IsTtl = Level == IPPROTO_IP && GuestOpt == static_cast<uint32_t>(SelectDetail::WiiIpTtl);
    const int Option = Level == SOL_SOCKET ? SelectDetail::MapSocketOption(static_cast<int>(GuestOpt))
                                           : (IsTtl ? IP_TTL : static_cast<int>(GuestOpt));
    int Value = static_cast<int>(Word0);

    // PIA restores the TTL after low-TTL NAT probes with 0 (the Wii U default); hosts reject that value.
    if (IsTtl && Value == 0) Value = SelectDetail::DefaultTtl;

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

int SocketLayer::Select(int Nfds, uint32_t& ReadBits, uint32_t& WriteBits, uint32_t& ExceptBits, int64_t TimeoutUs,
                        uint32_t& OutGuestErr) {
    if (Nfds < 0 || Nfds > SlotCount) return Fail(SocketErr::Invalid, OutGuestErr);

    const uint32_t Mask = Nfds == SlotCount ? ~0u : ((1u << Nfds) - 1u);
    const uint32_t Read = ReadBits & Mask;
    const uint32_t Write = WriteBits & Mask;
    const uint32_t Except = ExceptBits & Mask;
    const uint32_t All = Read | Write | Except;

    std::array<uint64_t, SlotCount> Generations{};
    std::unique_lock Lock(Mutex);
    for (int I = 0; I < Nfds; ++I) {
        if (!(All & (1u << I))) continue;

        const Slot* Entry = FindLocked(static_cast<uint32_t>(I));
        if (!Entry) return Fail(SocketErr::BadFd, OutGuestErr);
        Generations[I] = Entry->Generation;
    }

    const auto Started = std::chrono::steady_clock::now();
    while (true) {
        fd_set ReadSet;
        fd_set WriteSet;
        fd_set ExceptSet;
        FD_ZERO(&ReadSet);
        FD_ZERO(&WriteSet);
        FD_ZERO(&ExceptSet);

        uint32_t ReadOut = 0;
        uint32_t WriteOut = 0;
        uint32_t ExceptOut = 0;
        int Rc = 0;
        int MaxHost = -1;

        for (int I = 0; I < Nfds; ++I) {
            if (!(All & (1u << I))) continue;

            const Slot* Entry = FindLocked(static_cast<uint32_t>(I));
            if (!Entry || Entry->Generation != Generations[I]) return Fail(SocketErr::BadFd, OutGuestErr);
            if ((Read & (1u << I)) && !Entry->Inbox.empty()) {
                ReadOut |= 1u << I;
                ++Rc;
            }
#if !defined(_WIN32)
            if (Entry->Handle >= FD_SETSIZE) return Fail(SocketErr::BadFd, OutGuestErr);
            MaxHost = std::max(MaxHost, static_cast<int>(Entry->Handle));
#endif
            if (Read & (1u << I)) FD_SET(Entry->Handle, &ReadSet);
            if (Write & (1u << I)) FD_SET(Entry->Handle, &WriteSet);
            if (Except & (1u << I)) FD_SET(Entry->Handle, &ExceptSet);
        }

        if (All) {
            timeval Zero{};
            const int HostRc = ::select(MaxHost + 1, Read ? &ReadSet : nullptr, Write ? &WriteSet : nullptr,
                                        Except ? &ExceptSet : nullptr, &Zero);
            if (HostRc < 0) return Finish(HostRc, OutGuestErr);
            if (HostRc > 0) {
                for (int I = 0; I < Nfds; ++I) {
                    if (!(All & (1u << I))) continue;

                    const HostSocket Handle = Slots[I].Handle;
                    if (FD_ISSET(Handle, &ReadSet) && !(ReadOut & (1u << I))) {
                        ReadOut |= 1u << I;
                        ++Rc;
                    }
                    if (FD_ISSET(Handle, &WriteSet)) {
                        WriteOut |= 1u << I;
                        ++Rc;
                    }
                    if (FD_ISSET(Handle, &ExceptSet)) {
                        ExceptOut |= 1u << I;
                        ++Rc;
                    }
                }
            }
        }

        const auto Elapsed =
            std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - Started).count();
        const bool Expired = TimeoutUs >= 0 && Elapsed >= TimeoutUs;

        if (Rc > 0 || Expired || (!All && TimeoutUs < 0)) {
            ReadBits = ReadOut;
            WriteBits = WriteOut;
            ExceptBits = ExceptOut;
            return Finish(Rc, OutGuestErr);
        }

        InboxCv.wait_for(Lock, std::chrono::milliseconds(1), [&] {
            for (int I = 0; I < Nfds; ++I) {
                if (!(All & (1u << I))) continue;
                const Slot* Entry = FindLocked(static_cast<uint32_t>(I));
                if (!Entry || Entry->Generation != Generations[I]) return true;
                if ((Read & (1u << I)) && !Entry->Inbox.empty()) return true;
            }
            return false;
        });
    }
}

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Net
