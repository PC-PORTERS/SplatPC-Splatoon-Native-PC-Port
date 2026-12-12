#include "Addresses/StubsAddrs.hpp"
#include "Cafe/Nsysnet/NsysnetDetail.hpp"
#include "Core/MemoryAccess.hpp"
#include "Online/OnlineManager.hpp"

#include <algorithm>
#include <climits>
#include <cstring>

namespace SplatPortEngine::Runtime::Cafe::NsysnetDetail {

static int SendSingleDatagram(const CPUState* Cpu, uint32_t Fd, uint32_t Buffer, uint32_t Length, uint32_t Flags,
                              uint32_t AddrPtr, const char* LogTag, const char* BlockedLogTag, uint32_t& OutGuestErr) {
    sockaddr_in Sa{};
    GuestToHostSockaddr(Cpu->mem, AddrPtr, &Sa);
    if (Sa.sin_family != AF_INET) {
        OutGuestErr = Online::Backends::SocketErr::Family;
        return -1;
    }

    const Online::Backends::SocketEndpoint Dest{ntohl(Sa.sin_addr.s_addr), ntohs(Sa.sin_port)};
    const int Sent =
        Online::OnlineManager::ActiveBackend().SendTo(Fd, Cpu->mem + Buffer, Length, Flags, Dest, OutGuestErr);
    if (Sent < 0 && OutGuestErr == Online::Backends::SocketErr::Blocked) {
        NetPacketLog(BlockedLogTag, Fd, Dest.AddressHost, Dest.PortHost, Cpu->mem + Buffer, static_cast<int>(Length));
    } else {
        NetPacketLog(LogTag, Fd, Dest.AddressHost, Dest.PortHost, Cpu->mem + Buffer, Sent);
    }
    return Sent;
}

static void SocketSend(CPUState* Cpu) {
    const uint32_t Fd = Arg(Cpu, 0);
    const uint32_t Buffer = Arg(Cpu, 1);
    const uint32_t Length = Arg(Cpu, 2);
    const uint32_t Flags = Arg(Cpu, 3);
    if (Length > INT_MAX || !GuestBuffer(Cpu, Buffer, Length)) {
        NetFailGuest(Cpu, Online::Backends::SocketErr::Fault);
        return;
    }

    uint32_t GuestErr = 0u;
    const int Sent = Online::OnlineManager::ActiveBackend().Send(Fd, Cpu->mem + Buffer, Length, Flags, GuestErr);
    NetResultGuest(Cpu, Sent, GuestErr);
}

static void SocketRecv(CPUState* Cpu) {
    const uint32_t Fd = Arg(Cpu, 0);
    const uint32_t Buffer = Arg(Cpu, 1);
    const uint32_t Length = Arg(Cpu, 2);
    const uint32_t Flags = Arg(Cpu, 3);
    if (Length > INT_MAX || !GuestBuffer(Cpu, Buffer, Length)) {
        NetFailGuest(Cpu, Online::Backends::SocketErr::Fault);
        return;
    }

    uint32_t GuestErr = 0u;
    const int Received = Online::OnlineManager::ActiveBackend().Recv(Fd, Cpu->mem + Buffer, Length, Flags, GuestErr);
    NetResultGuest(Cpu, Received, GuestErr);
}

static void SocketSendTo(CPUState* Cpu) {
    const uint32_t Fd = Arg(Cpu, 0);
    const uint32_t Buffer = Arg(Cpu, 1);
    const uint32_t Length = Arg(Cpu, 2);
    const uint32_t Flags = Arg(Cpu, 3);
    const uint32_t AddrPtr = Arg(Cpu, 4);
    const uint32_t AddrLen = Arg(Cpu, 5);
    if (Length > INT_MAX || !GuestBuffer(Cpu, Buffer, Length) || AddrLen < 16u || !GuestBuffer(Cpu, AddrPtr, 16u)) {
        NetFailGuest(Cpu, Online::Backends::SocketErr::Fault);
        return;
    }

    uint32_t GuestErr = 0u;
    const int Sent = SendSingleDatagram(Cpu, Fd, Buffer, Length, Flags, AddrPtr, "sendto", "sendto BLOCKED", GuestErr);
    NetResultGuest(Cpu, Sent, GuestErr);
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
        NetFailGuest(Cpu, Online::Backends::SocketErr::Fault);
        return;
    }
    if (AddrPtr) Capacity = Read32(Cpu->mem, AddrLenPtr);

    Online::Backends::SocketEndpoint Src{};
    uint32_t GuestErr = 0u;
    const int Received =
        Online::OnlineManager::ActiveBackend().RecvFrom(Fd, Cpu->mem + Buffer, Length, Flags, &Src, GuestErr);

    if (Received >= 0) {
        if (AddrPtr) {
            EndpointToGuestSockaddr(Cpu->mem, AddrPtr, Src, Capacity);
            Write32(Cpu->mem, AddrLenPtr, 16u);
        }
        NetPacketLog("recvfrom", Fd, Src.AddressHost, Src.PortHost, Cpu->mem + Buffer, Received);
    }
    NetResultGuest(Cpu, Received, GuestErr);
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
    const uint32_t Fd = Arg(Cpu, 0);
    const uint32_t Buffer = Arg(Cpu, 1);
    const uint32_t Length = Arg(Cpu, 2);
    const uint32_t Flags = Arg(Cpu, 3);
    const uint32_t AddrsPtr = Arg(Cpu, 4);
    const uint32_t Count = Arg(Cpu, 5);
    if (Count == 0u || Count > 32u) {
        NetFailGuest(Cpu, Online::Backends::SocketErr::Invalid);
        return;
    }
    if (Length > INT_MAX || !GuestBuffer(Cpu, Buffer, Length) || !GuestBuffer(Cpu, AddrsPtr, Count * 16u)) {
        NetFailGuest(Cpu, Online::Backends::SocketErr::Fault);
        return;
    }

    int FirstSent = -1;
    uint32_t LastErr = 0u;
    for (uint32_t I = 0u; I < Count; ++I) {
        uint32_t Err = 0u;
        const int Sent = SendSingleDatagram(Cpu, Fd, Buffer, Length, Flags, AddrsPtr + I * 16u, "sendto_multi",
                                            "sendto_multi BLOCKED", Err);
        if (Sent >= 0) {
            if (FirstSent < 0) FirstSent = Sent;
        } else {
            LastErr = Err;
        }
    }

    if (FirstSent >= 0) {
        NetResultGuest(Cpu, FirstSent, 0u);
    } else {
        NetFailGuest(Cpu, LastErr);
    }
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
