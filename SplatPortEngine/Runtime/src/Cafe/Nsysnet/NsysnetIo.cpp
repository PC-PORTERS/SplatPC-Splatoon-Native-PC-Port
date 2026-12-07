#include "Addresses/StubsAddrs.hpp"
#include "Cafe/Nsysnet/NsysnetDetail.hpp"
#include "Core/MemoryAccess.hpp"
#include "Utils.hpp"

#include <algorithm>
#include <climits>
#include <cstring>

namespace SplatPortEngine::Runtime::Cafe::NsysnetDetail {

static void SocketSend(CPUState* Cpu) {
    const uint32_t Fd = Arg(Cpu, 0);
    const uint32_t Buffer = Arg(Cpu, 1);
    const uint32_t Length = Arg(Cpu, 2);
    const uint32_t Flags = Arg(Cpu, 3);
    if (Length > INT_MAX || !GuestBuffer(Cpu, Buffer, Length)) {
        NetFail(Cpu, ErrFault);
        return;
    }

    const int Sent = SocketIo(Fd, Flags, [&](HostSocket S, int HostFlags) {
        return static_cast<int>(
            ::send(S, reinterpret_cast<const char*>(Cpu->mem + Buffer), static_cast<int>(Length), HostFlags));
    });
    Ret(Cpu) = static_cast<uint32_t>(Sent);
}

static void SocketRecv(CPUState* Cpu) {
    const uint32_t Fd = Arg(Cpu, 0);
    const uint32_t Buffer = Arg(Cpu, 1);
    const uint32_t Length = Arg(Cpu, 2);
    const uint32_t Flags = Arg(Cpu, 3);
    if (Length > INT_MAX || !GuestBuffer(Cpu, Buffer, Length)) {
        NetFail(Cpu, ErrFault);
        return;
    }

    const int Received = SocketIo(Fd, Flags, [&](HostSocket S, int HostFlags) {
        return static_cast<int>(
            ::recv(S, reinterpret_cast<char*>(Cpu->mem + Buffer), static_cast<int>(Length), HostFlags));
    });
    Ret(Cpu) = static_cast<uint32_t>(Received);
}

static void SocketSendTo(CPUState* Cpu) {
    const uint32_t Fd = Arg(Cpu, 0);
    const uint32_t Buffer = Arg(Cpu, 1);
    const uint32_t Length = Arg(Cpu, 2);
    const uint32_t Flags = Arg(Cpu, 3);
    const uint32_t AddrPtr = Arg(Cpu, 4);
    const uint32_t AddrLen = Arg(Cpu, 5);
    if (Length > INT_MAX || !GuestBuffer(Cpu, Buffer, Length) || AddrLen < 16u || !GuestBuffer(Cpu, AddrPtr, 16u)) {
        NetFail(Cpu, ErrFault);
        return;
    }

    sockaddr_in Sa{};
    GuestToHostSockaddr(Cpu->mem, AddrPtr, &Sa);
    if (Sa.sin_family != AF_INET) {
        NetFail(Cpu, ErrFamily);
        return;
    }

    const uint32_t Dest = ntohl(Sa.sin_addr.s_addr);
    // Online mode allows any unicast peer learned from NAT traversal since station URLs are inside NEX payloads.
    if (!GetNetPolicy().AllowDestination(Dest) && !(GetNetPolicy().IsOnline() && GetNetPolicy().AddPeer(Dest))) {
        NetPacketLog("sendto BLOCKED", Fd, Dest, ntohs(Sa.sin_port), Cpu->mem + Buffer, static_cast<int>(Length));
        NetFail(Cpu, ErrBlocked);
        return;
    }

    const int Sent = SocketIo(Fd, Flags, [&](HostSocket S, int HostFlags) {
        return static_cast<int>(::sendto(S, reinterpret_cast<const char*>(Cpu->mem + Buffer), static_cast<int>(Length),
                                         HostFlags, reinterpret_cast<sockaddr*>(&Sa), sizeof(Sa)));
    });
    NetPacketLog("sendto", Fd, Dest, ntohs(Sa.sin_port), Cpu->mem + Buffer, Sent);
    Ret(Cpu) = static_cast<uint32_t>(Sent);
}

static void SocketRecvFrom(CPUState* Cpu) {
    const uint32_t Fd = Arg(Cpu, 0);
    const uint32_t Buffer = Arg(Cpu, 1);
    const uint32_t Length = Arg(Cpu, 2);
    const uint32_t Flags = Arg(Cpu, 3);
    const uint32_t AddrPtr = Arg(Cpu, 4);
    const uint32_t AddrLenPtr = Arg(Cpu, 5);

    uint32_t Capacity = 0;
    if (Length > INT_MAX || !GuestBuffer(Cpu, Buffer, Length) ||
        (AddrPtr && (!GuestBuffer(Cpu, AddrLenPtr, 4u) ||
                     !GuestBuffer(Cpu, AddrPtr, std::min(Read32(Cpu->mem, AddrLenPtr), 16u))))) {
        NetFail(Cpu, ErrFault);
        return;
    }
    if (AddrPtr) Capacity = Read32(Cpu->mem, AddrLenPtr);

    sockaddr_in Sa{};
    socklen_t Size = sizeof(Sa);
    static const bool StrictIn = [] {
        const std::string Value = Utils::GetEnv("SPLATPORT_STRICT_UDP_IN");
        return !Value.empty() && Value[0] == '1';
    }();

    const int Received = SocketIo(Fd, Flags, [&](HostSocket S, int HostFlags) {
        while (true) {
            Size = sizeof(Sa);
            const int Rc =
                static_cast<int>(::recvfrom(S, reinterpret_cast<char*>(Cpu->mem + Buffer), static_cast<int>(Length),
                                            HostFlags, reinterpret_cast<sockaddr*>(&Sa), &Size));
            if (Rc >= 0 && StrictIn && GetNetPolicy().IsOnline() &&
                !GetNetPolicy().AllowDestination(ntohl(Sa.sin_addr.s_addr))) {
                NetPacketLog("recvfrom DROPPED", Fd, ntohl(Sa.sin_addr.s_addr), ntohs(Sa.sin_port), Cpu->mem + Buffer,
                             Rc);
                continue;
            }
            return Rc;
        }
    });

    if (Received >= 0) {
        if (AddrPtr) {
            HostToGuestSockaddr(Cpu->mem, AddrPtr, &Sa, Capacity);
            Write32(Cpu->mem, AddrLenPtr, 16u);
        }
        NetPacketLog("recvfrom", Fd, ntohl(Sa.sin_addr.s_addr), ntohs(Sa.sin_port), Cpu->mem + Buffer, Received);
    }
    Ret(Cpu) = static_cast<uint32_t>(Received);
}

// PIA Socket::RecvFrom passes flags 0x60 (MSG_DONTWAIT | 0x40) requesting extended info; clear 0x40 and zero `extra`.
static void SocketRecvFromEx(CPUState* Cpu) {
    const uint32_t Extra = Arg(Cpu, 6);
    const uint32_t ExtraLen = std::min<uint32_t>(Arg(Cpu, 7), 64u);
    Cpu->r[6] &= ~0x40u;
    SocketRecvFrom(Cpu);
    if (static_cast<int32_t>(Ret(Cpu)) >= 0 && Extra && GuestBuffer(Cpu, Extra, ExtraLen)) {
        std::memset(Cpu->mem + Extra, 0, ExtraLen);
    }
}

static void SocketSendToMulti(CPUState* Cpu) {
    Ret(Cpu) = 0u;
}

void RegisterIo(CPUState* Cpu) {
#ifdef ADDR_send
    SPLAT_NET_REG(Cpu, ADDR_send, "send", SocketSend);
#endif
#ifdef ADDR_recv
    SPLAT_NET_REG(Cpu, ADDR_recv, "recv", SocketRecv);
#endif
#ifdef ADDR_sendto
    SPLAT_NET_REG(Cpu, ADDR_sendto, "sendto", SocketSendTo);
#endif
#ifdef ADDR_recvfrom
    SPLAT_NET_REG(Cpu, ADDR_recvfrom, "recvfrom", SocketRecvFrom);
#endif
#ifdef ADDR_recvfrom_ex
    SPLAT_NET_REG(Cpu, ADDR_recvfrom_ex, "recvfrom_ex", SocketRecvFromEx);
#endif
#ifdef ADDR_sendto_multi
    SPLAT_NET_REG(Cpu, ADDR_sendto_multi, "sendto_multi", SocketSendToMulti);
#endif
}

} // namespace SplatPortEngine::Runtime::Cafe::NsysnetDetail
