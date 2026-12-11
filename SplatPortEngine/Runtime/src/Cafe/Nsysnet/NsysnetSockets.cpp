#include "Addresses/StubsAddrs.hpp"
#include "Cafe/Nsysnet/NsysnetDetail.hpp"
#include "Core/Dispatch.hpp"
#include "Core/MemoryAccess.hpp"
#include "GameRevision.hpp"
#include "Online/OnlineManager.hpp"
#include "Utils.hpp"

#include <algorithm>
#include <cstdio>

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

static void MwSocket(CPUState* Cpu) {
    const int Domain = static_cast<int>(Arg(Cpu, 0));
    const int Type = static_cast<int>(Arg(Cpu, 1));
    const int Protocol = static_cast<int>(Arg(Cpu, 2));

    uint32_t GuestErr = 0u;
    const int Rc = Online::OnlineManager::ActiveBackend().Socket(Domain, Type, Protocol, GuestErr);
    NetResultGuest(Cpu, Rc, GuestErr);
}

static void SocketClose(CPUState* Cpu) {
    const uint32_t Fd = Arg(Cpu, 0);
    uint32_t GuestErr = 0u;
    const int Rc = Online::OnlineManager::ActiveBackend().Close(Fd, GuestErr);
    NetResultGuest(Cpu, Rc, GuestErr);
}

static void SocketLastErr(CPUState* Cpu) {
    Ret(Cpu) = GetGuestSocketError();
}

static void SocketBind(CPUState* Cpu) {
    const uint32_t Fd = Arg(Cpu, 0);
    const uint32_t AddrPtr = Arg(Cpu, 1);
    const uint32_t Len = Arg(Cpu, 2);
    if (Len < 16u || !GuestBuffer(Cpu, AddrPtr, 16u)) {
        NetFailGuest(Cpu, Online::Backends::SocketErr::Fault);
        return;
    }

    sockaddr_in Sa{};
    GuestToHostSockaddr(Cpu->mem, AddrPtr, &Sa);
    if (Sa.sin_family != AF_INET) {
        NetFailGuest(Cpu, Online::Backends::SocketErr::Family);
        return;
    }

    const Online::Backends::SocketEndpoint Local{ntohl(Sa.sin_addr.s_addr), ntohs(Sa.sin_port)};
    uint32_t GuestErr = 0u;
    auto& Backend = Online::OnlineManager::ActiveBackend();
    const int Rc = Backend.Bind(Fd, Local, GuestErr);
    NetResultGuest(Cpu, Rc, GuestErr);

    if (NetTraceFile() && Rc == 0) {
        Online::Backends::SocketEndpoint Bound{};
        uint32_t NameErr = 0u;
        Backend.GetSockName(Fd, Bound, NameErr);
        char Detail[96];
        std::snprintf(Detail, sizeof(Detail), "fd=%u requested=%u bound=%u", Fd, unsigned(Local.PortHost),
                      unsigned(Bound.PortHost));
        NetNote("bind", Detail);
    }
}

#ifdef ADDR_connect
static void SocketConnect(CPUState* Cpu) {
    const uint32_t Fd = Arg(Cpu, 0);
    const uint32_t AddrPtr = Arg(Cpu, 1);
    const uint32_t Len = Arg(Cpu, 2);
    if (Len < 16u || !GuestBuffer(Cpu, AddrPtr, 16u)) {
        NetFailGuest(Cpu, Online::Backends::SocketErr::Fault);
        return;
    }

    sockaddr_in Sa{};
    GuestToHostSockaddr(Cpu->mem, AddrPtr, &Sa);
    if (Sa.sin_family != AF_INET) {
        NetFailGuest(Cpu, Online::Backends::SocketErr::Family);
        return;
    }

    const Online::Backends::SocketEndpoint Remote{ntohl(Sa.sin_addr.s_addr), ntohs(Sa.sin_port)};
    uint32_t GuestErr = 0u;
    const int Rc = Online::OnlineManager::ActiveBackend().Connect(Fd, Remote, GuestErr);
    NetResultGuest(Cpu, Rc, GuestErr);
}
#endif

static void SocketShutdown(CPUState* Cpu) {
    const uint32_t Fd = Arg(Cpu, 0);
    const int How = static_cast<int>(Arg(Cpu, 1));
    uint32_t GuestErr = 0u;
    const int Rc = Online::OnlineManager::ActiveBackend().ShutdownSocket(Fd, How, GuestErr);
    NetResultGuest(Cpu, Rc, GuestErr);
}

static void SocketGetSockName(CPUState* Cpu) {
    const uint32_t Fd = Arg(Cpu, 0);
    const uint32_t AddrPtr = Arg(Cpu, 1);
    const uint32_t LenPtr = Arg(Cpu, 2);
    if (!GuestBuffer(Cpu, LenPtr, 4u)) {
        NetFailGuest(Cpu, Online::Backends::SocketErr::Fault);
        return;
    }

    const uint32_t Capacity = Read32(Cpu->mem, LenPtr);
    if (!AddrPtr || !GuestBuffer(Cpu, AddrPtr, std::min(Capacity, 16u))) {
        NetFailGuest(Cpu, Online::Backends::SocketErr::Fault);
        return;
    }

    Online::Backends::SocketEndpoint Local{};
    uint32_t GuestErr = 0u;
    const int Rc = Online::OnlineManager::ActiveBackend().GetSockName(Fd, Local, GuestErr);
    NetResultGuest(Cpu, Rc, GuestErr);
    if (Rc == 0) {
        EndpointToGuestSockaddr(Cpu->mem, AddrPtr, Local, Capacity);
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

#if SPLATPORT_GAME_REVISION == 288
static HostFunc OriginalPrudpBind = nullptr;

// Override the port reported by PRUDPSocket::Bind with the router's virtual endpoint port
// while leaving the host OS socket bound to its collision-free ephemeral port.
static void PrudpBindHook(CPUState* Cpu) {
    const uint32_t PortPtr = Arg(Cpu, 1);
    if (OriginalPrudpBind) OriginalPrudpBind(Cpu);
    if (Ret(Cpu) == 0u || !PortPtr || !GuestBuffer(Cpu, PortPtr, 2u)) return;

    const auto& Backend = Online::OnlineManager::ActiveBackend();
    const uint16_t VirtualPort = Backend.IsOnline() ? Backend.VirtualLocalPort() : 0u;
    if (VirtualPort != 0u) {
        Write16(Cpu->mem, PortPtr, VirtualPort);
    }
}
#endif

void InstallSocketVirtualPortHook(CPUState* Cpu) {
#if SPLATPORT_GAME_REVISION == 288
    constexpr uint32_t PrudpBindAddr = 0x02B62348u;
    const uint32_t Index = PrudpBindAddr >> 2;
    if (!Cpu || !Cpu->dispatch_table || Index >= Cpu->dispatch_size) return;

    OriginalPrudpBind = Cpu->dispatch_table[Index];
    if (OriginalPrudpBind) RegisterFunc(Cpu, PrudpBindAddr, &PrudpBindHook);
#else
    (void)Cpu;
#endif
}

} // namespace SplatPortEngine::Runtime::Cafe::NsysnetDetail
