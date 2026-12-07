#include "Addresses/StubsAddrs.hpp"
#include "Cafe/Nsysnet/NsysnetDetail.hpp"
#include "Core/MemoryAccess.hpp"
#include "Utils.hpp"

#include <algorithm>
#include <cstdio>
#include <utility>

namespace SplatPortEngine::Runtime::Cafe::NsysnetDetail {

static void SocketLibInit(CPUState* Cpu) {
#if defined(_WIN32)
    WSADATA Wd;
    WSAStartup(MAKEWORD(2, 2), &Wd);
#endif
    Utils::TraceLog(Utils::LogLevel::Info, "nsysnet", "socket_lib_init");
    Ret(Cpu) = 0u;
}

static void NsslInit(CPUState* Cpu) {
    Ret(Cpu) = 0u;
}

static void SetResolverAllocator(CPUState* Cpu) {
    (void)Cpu;
}

#if defined(_WIN32)
// Windows fails the next recvfrom of a UDP socket after an ICMP error (e.g. TTL exceeded on NAT probes).
static void IgnoreUdpIcmpErrors(SOCKET S) {
    static constexpr std::pair<DWORD, const char*> Controls[] = {
        {SIO_UDP_CONNRESET, "SIO_UDP_CONNRESET"},
        {SIO_UDP_NETRESET, "SIO_UDP_NETRESET"},
    };
    for (const auto& [Control, Name] : Controls) {
        BOOL Off = FALSE;
        DWORD Bytes = 0;
        if (WSAIoctl(S, Control, &Off, sizeof(Off), nullptr, 0, &Bytes, nullptr, nullptr) != 0) {
            Utils::TraceLog(Utils::LogLevel::Warning, "nsysnet",
                            "%s could not be turned off (error %d): ICMP errors may break P2P", Name,
                            WSAGetLastError());
        }
    }
}
#endif

static void MwSocket(CPUState* Cpu) {
    const uint32_t Domain = Arg(Cpu, 0);
    const uint32_t Type = Arg(Cpu, 1);
    const uint32_t Protocol = Arg(Cpu, 2);
    if (Domain != AF_INET) {
        NetFail(Cpu, ErrFamily);
        return;
    }

    std::lock_guard Lock(SocketIoMutex());
    const HostSocket S = ::socket(static_cast<int>(Domain), static_cast<int>(Type), static_cast<int>(Protocol));
    if (S == InvalidHostSocket) {
        NetResult(Cpu, -1);
        return;
    }

#if defined(_WIN32)
    u_long Mode = 1;
    const int Rc = ioctlsocket(S, FIONBIO, &Mode);
#else
    const int Rc = fcntl(S, F_SETFL, fcntl(S, F_GETFL, 0) | O_NONBLOCK);
#endif
    if (Rc < 0) {
        const int Err = LastHostSocketError();
        CloseHostSocket(S);
        NetFail(Cpu, Err);
        return;
    }

    const int Fd = GetFdTable().Add(S);
    if (Fd < 0) {
        CloseHostSocket(S);
        NetFail(Cpu, ErrFull);
        return;
    }

    auto& State = SocketModes()[Fd];
    State.Nonblocking = false;
    ++State.Generation;
#if defined(_WIN32)
    if (Type == SOCK_DGRAM) IgnoreUdpIcmpErrors(S);
#endif
    NetResult(Cpu, Fd);
}

static void SocketClose(CPUState* Cpu) {
    const uint32_t Fd = Arg(Cpu, 0);
    std::lock_guard Lock(SocketIoMutex());
    const HostSocket S = GetFdTable().Remove(static_cast<int>(Fd));
    if (S == InvalidHostSocket) {
        NetFail(Cpu, ErrBadFd);
        return;
    }
    ++SocketModes()[Fd].Generation;
    NetResult(Cpu, CloseHostSocket(S));
}

static void SocketLastErr(CPUState* Cpu) {
    Ret(Cpu) = GetGuestSocketError();
}

static void SocketBind(CPUState* Cpu) {
    const uint32_t Fd = Arg(Cpu, 0);
    const uint32_t AddrPtr = Arg(Cpu, 1);
    const uint32_t Len = Arg(Cpu, 2);
    if (Len < 16u || !GuestBuffer(Cpu, AddrPtr, 16u)) {
        NetFail(Cpu, ErrFault);
        return;
    }

    sockaddr_in Sa{};
    GuestToHostSockaddr(Cpu->mem, AddrPtr, &Sa);
    if (Sa.sin_family != AF_INET) {
        NetFail(Cpu, ErrFamily);
        return;
    }
    Sa.sin_addr.s_addr = htonl(GetNetPolicy().BindAddress(ntohl(Sa.sin_addr.s_addr)));

    std::lock_guard Lock(SocketIoMutex());
    const HostSocket S = GetHostSocket(Fd);
    if (S == InvalidHostSocket) {
        NetFail(Cpu, ErrBadFd);
        return;
    }

    NetResult(Cpu, ::bind(S, reinterpret_cast<sockaddr*>(&Sa), sizeof(Sa)));
    if (NetTraceFile()) {
        sockaddr_in Local{};
        socklen_t Size = sizeof(Local);
        ::getsockname(S, reinterpret_cast<sockaddr*>(&Local), &Size);
        char Detail[96];
        std::snprintf(Detail, sizeof(Detail), "fd=%u requested=%u bound=%u", Fd, unsigned(ntohs(Sa.sin_port)),
                      unsigned(ntohs(Local.sin_port)));
        NetNote("bind", Detail);
    }
}

#ifdef ADDR_connect
static void SocketConnect(CPUState* Cpu) {
    const uint32_t Fd = Arg(Cpu, 0);
    const uint32_t AddrPtr = Arg(Cpu, 1);
    const uint32_t Len = Arg(Cpu, 2);
    if (Len < 16u || !GuestBuffer(Cpu, AddrPtr, 16u)) {
        NetFail(Cpu, ErrFault);
        return;
    }

    sockaddr_in Sa{};
    GuestToHostSockaddr(Cpu->mem, AddrPtr, &Sa);
    if (!GetNetPolicy().AllowDestination(ntohl(Sa.sin_addr.s_addr))) {
        NetFail(Cpu, ErrBlocked);
        return;
    }

    std::lock_guard Lock(SocketIoMutex());
    const HostSocket S = GetHostSocket(Fd);
    if (S == InvalidHostSocket) {
        NetFail(Cpu, ErrBadFd);
        return;
    }
    NetResult(Cpu, ::connect(S, reinterpret_cast<sockaddr*>(&Sa), sizeof(Sa)));
}
#endif

static void SocketShutdown(CPUState* Cpu) {
    const uint32_t Fd = Arg(Cpu, 0);
    const uint32_t How = Arg(Cpu, 1);
    std::lock_guard Lock(SocketIoMutex());
    const HostSocket S = GetHostSocket(Fd);
    if (S == InvalidHostSocket)
        NetFail(Cpu, ErrBadFd);
    else
        NetResult(Cpu, ::shutdown(S, static_cast<int>(How)));
}

static void SocketGetSockName(CPUState* Cpu) {
    const uint32_t Fd = Arg(Cpu, 0);
    const uint32_t AddrPtr = Arg(Cpu, 1);
    const uint32_t LenPtr = Arg(Cpu, 2);
    if (!GuestBuffer(Cpu, LenPtr, 4u)) {
        NetFail(Cpu, ErrFault);
        return;
    }

    const uint32_t Capacity = Read32(Cpu->mem, LenPtr);
    if (!AddrPtr || !GuestBuffer(Cpu, AddrPtr, std::min(Capacity, 16u))) {
        NetFail(Cpu, ErrFault);
        return;
    }

    std::lock_guard Lock(SocketIoMutex());
    const HostSocket S = GetHostSocket(Fd);
    if (S == InvalidHostSocket) {
        NetFail(Cpu, ErrBadFd);
        return;
    }

    sockaddr_in Sa{};
    socklen_t Size = sizeof(Sa);
    const int Rc = ::getsockname(S, reinterpret_cast<sockaddr*>(&Sa), &Size);
    NetResult(Cpu, Rc);
    if (Rc == 0) {
        HostToGuestSockaddr(Cpu->mem, AddrPtr, &Sa, Capacity);
        Write32(Cpu->mem, LenPtr, 16u);
    }
}

void RegisterSockets(CPUState* Cpu) {
#ifdef ADDR_socket_lib_init
    SPLAT_NET_REG(Cpu, ADDR_socket_lib_init, "socket_lib_init", SocketLibInit);
#endif
#ifdef ADDR_NSSLInit
    SPLAT_NET_REG(Cpu, ADDR_NSSLInit, "NSSLInit", NsslInit);
#endif
#ifdef ADDR_set_resolver_allocator
    SPLAT_NET_REG(Cpu, ADDR_set_resolver_allocator, "set_resolver_allocator", SetResolverAllocator);
#endif
#ifdef ADDR_mw_socket
    SPLAT_NET_REG(Cpu, ADDR_mw_socket, "mw_socket", MwSocket);
#endif
#ifdef ADDR_socketclose
    SPLAT_NET_REG(Cpu, ADDR_socketclose, "socketclose", SocketClose);
#endif
#ifdef ADDR_socketlasterr
    SPLAT_NET_REG(Cpu, ADDR_socketlasterr, "socketlasterr", SocketLastErr);
#endif
#ifdef ADDR_bind
    SPLAT_NET_REG(Cpu, ADDR_bind, "bind", SocketBind);
#endif
#ifdef ADDR_connect
    SPLAT_NET_REG(Cpu, ADDR_connect, "connect", SocketConnect);
#endif
#ifdef ADDR_shutdown
    SPLAT_NET_REG(Cpu, ADDR_shutdown, "shutdown", SocketShutdown);
#endif
#ifdef ADDR_getsockname
    SPLAT_NET_REG(Cpu, ADDR_getsockname, "getsockname", SocketGetSockName);
#endif
}

} // namespace SplatPortEngine::Runtime::Cafe::NsysnetDetail
