#include "Addresses/StubsAddrs.hpp"
#include "Cafe/Nsysnet/NsysnetDetail.hpp"
#include "Core/MemoryAccess.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <thread>

namespace SplatPortEngine::Runtime::Cafe::NsysnetDetail {

static constexpr int WiiIpTtl = 4;
static constexpr int DefaultTtl = 64;

static void SocketSelect(CPUState* Cpu) {
    const int Nfds = static_cast<int>(Arg(Cpu, 0));
    const uint32_t ReadPtr = Arg(Cpu, 1);
    const uint32_t WritePtr = Arg(Cpu, 2);
    const uint32_t ExceptPtr = Arg(Cpu, 3);
    const uint32_t TimePtr = Arg(Cpu, 4);

    if (Nfds < 0 || Nfds > 32) {
        NetFail(Cpu, ErrInvalid);
        return;
    }
    for (uint32_t Ptr : {ReadPtr, WritePtr, ExceptPtr}) {
        if (Ptr && !GuestBuffer(Cpu, Ptr, 4u)) {
            NetFail(Cpu, ErrFault);
            return;
        }
    }
    if (TimePtr && !GuestBuffer(Cpu, TimePtr, 8u)) {
        NetFail(Cpu, ErrFault);
        return;
    }

    int64_t TimeoutUs = -1;
    if (TimePtr) {
        const int32_t Sec = static_cast<int32_t>(Read32(Cpu->mem, TimePtr));
        const int32_t Us = static_cast<int32_t>(Read32(Cpu->mem, TimePtr + 4u));
        if (Sec < 0 || Us < 0 || Us >= static_cast<int32_t>(MicrosPerSecond)) {
            NetFail(Cpu, ErrInvalid);
            return;
        }
        TimeoutUs = int64_t(Sec) * static_cast<int64_t>(MicrosPerSecond) + Us;
    }

    const uint32_t Mask = (Nfds == 32) ? ~0u : ((1u << Nfds) - 1u);
    const uint32_t ReadBits = ReadPtr ? (Read32(Cpu->mem, ReadPtr) & Mask) : 0u;
    const uint32_t WriteBits = WritePtr ? (Read32(Cpu->mem, WritePtr) & Mask) : 0u;
    const uint32_t ExceptBits = ExceptPtr ? (Read32(Cpu->mem, ExceptPtr) & Mask) : 0u;
    const uint32_t AllBits = ReadBits | WriteBits | ExceptBits;

    std::array<uint64_t, 32> Generations{};
    {
        std::lock_guard Lock(SocketIoMutex());
        for (int I = 0; I < Nfds; ++I) {
            if (AllBits & (1u << I)) {
                if (GetFdTable().Get(I) == InvalidHostSocket) {
                    NetFail(Cpu, ErrBadFd);
                    return;
                }
                Generations[I] = SocketModes()[I].Generation;
            }
        }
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

        {
            std::lock_guard Lock(SocketIoMutex());
            for (int I = 0; I < Nfds; ++I) {
                if (!(AllBits & (1u << I))) continue;
                const HostSocket H = GetFdTable().Get(I);
                if (H == InvalidHostSocket || Generations[I] != SocketModes()[I].Generation) {
                    NetFail(Cpu, ErrBadFd);
                    return;
                }
#if !defined(_WIN32)
                if (H >= FD_SETSIZE) {
                    NetFail(Cpu, ErrBadFd);
                    return;
                }
                MaxHost = std::max(MaxHost, static_cast<int>(H));
#endif
                if (ReadBits & (1u << I)) FD_SET(H, &ReadSet);
                if (WriteBits & (1u << I)) FD_SET(H, &WriteSet);
                if (ExceptBits & (1u << I)) FD_SET(H, &ExceptSet);
            }

            if (AllBits) {
                timeval Zero{};
                Rc = ::select(MaxHost + 1, ReadPtr ? &ReadSet : nullptr, WritePtr ? &WriteSet : nullptr,
                              ExceptPtr ? &ExceptSet : nullptr, &Zero);
            }
            if (Rc < 0) {
                NetResult(Cpu, Rc);
                return;
            }
            if (Rc > 0) {
                for (int I = 0; I < Nfds; ++I) {
                    if (!(AllBits & (1u << I))) continue;
                    const HostSocket H = GetFdTable().Get(I);
                    if (FD_ISSET(H, &ReadSet)) ReadOut |= 1u << I;
                    if (FD_ISSET(H, &WriteSet)) WriteOut |= 1u << I;
                    if (FD_ISSET(H, &ExceptSet)) ExceptOut |= 1u << I;
                }
            }
        }

        const bool Expired =
            TimeoutUs >= 0 &&
            std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - Started).count() >=
                TimeoutUs;
        if (Rc > 0 || Expired || (!AllBits && TimeoutUs < 0)) {
            if (ReadPtr) Write32(Cpu->mem, ReadPtr, ReadOut);
            if (WritePtr) Write32(Cpu->mem, WritePtr, WriteOut);
            if (ExceptPtr) Write32(Cpu->mem, ExceptPtr, ExceptOut);
            NetResult(Cpu, Rc);
            return;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

static int MapLevel(int WiiLevel) {
    if (WiiLevel == 0xFFFF || WiiLevel == -1) return SOL_SOCKET;
    if (WiiLevel == 6) return IPPROTO_TCP;
    if (WiiLevel == 0) return IPPROTO_IP;
    return WiiLevel;
}

static int MapSoOption(int WiiOpt) {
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

static void SocketSetSockOpt(CPUState* Cpu) {
    const uint32_t Fd = Arg(Cpu, 0);
    const int Level = MapLevel(static_cast<int>(Arg(Cpu, 1)));
    const uint32_t Opt = Arg(Cpu, 2);
    const uint32_t ValPtr = Arg(Cpu, 3);
    const uint32_t ValLen = Arg(Cpu, 4);

    std::lock_guard Lock(SocketIoMutex());
    const HostSocket S = GetHostSocket(Fd);
    if (S == InvalidHostSocket) {
        NetFail(Cpu, ErrBadFd);
        return;
    }

    if (Level == SOL_SOCKET && Opt >= 0x1014u && Opt <= 0x1016u) {
        if ((Opt == 0x1016u && (ValLen != 4u || !GuestBuffer(Cpu, ValPtr, 4u))) ||
            (Opt != 0x1016u && ValLen != 0u && (ValLen != 4u || !GuestBuffer(Cpu, ValPtr, 4u)))) {
            NetFail(Cpu, ErrInvalid);
            return;
        }
        SocketModes()[Fd].Nonblocking = (Opt == 0x1014u) || (Opt == 0x1016u && Read32(Cpu->mem, ValPtr) != 0u);
        NetResult(Cpu, 0);
        return;
    }

    if (!GuestBuffer(Cpu, ValPtr, ValLen) || (ValLen != 4u && !(Level == SOL_SOCKET && Opt == 0x80u && ValLen == 8u))) {
        NetFail(Cpu, ErrInvalid);
        return;
    }

    const bool IsTtl = (Level == IPPROTO_IP && Opt == static_cast<uint32_t>(WiiIpTtl));
    const int Option = (Level == SOL_SOCKET) ? MapSoOption(static_cast<int>(Opt)) : (IsTtl ? IP_TTL : int(Opt));
    int Value = static_cast<int>(Read32(Cpu->mem, ValPtr));
    // PIA restores TTL after low-TTL NAT probes with IP_TTL 0 (Wii U default); map 0 to DefaultTtl.
    if (IsTtl && Value == 0) Value = DefaultTtl;

    if (Level == SOL_SOCKET && Opt == 0x80u) {
        const uint32_t Seconds = Read32(Cpu->mem, ValPtr + 4u);
        if (Seconds > 65535u) {
            NetFail(Cpu, ErrInvalid);
            return;
        }
        linger LingerVal{};
        LingerVal.l_onoff = Value != 0;
        LingerVal.l_linger = static_cast<decltype(LingerVal.l_linger)>(Seconds);
        NetResult(Cpu, ::setsockopt(S, Level, Option, reinterpret_cast<const char*>(&LingerVal), sizeof(LingerVal)));
        return;
    }

    NetResult(Cpu, ::setsockopt(S, Level, Option, reinterpret_cast<const char*>(&Value), sizeof(Value)));
}

void RegisterSelect(CPUState* Cpu) {
#ifdef ADDR_select
    SPLAT_NET_REG(Cpu, ADDR_select, "select", SocketSelect);
#endif
#ifdef ADDR_setsockopt
    SPLAT_NET_REG(Cpu, ADDR_setsockopt, "setsockopt", SocketSetSockOpt);
#endif
}

} // namespace SplatPortEngine::Runtime::Cafe::NsysnetDetail
