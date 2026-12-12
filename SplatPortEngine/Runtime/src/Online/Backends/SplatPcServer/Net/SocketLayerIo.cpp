#include "Cafe/Nsysnet/SocketAbi.hpp"
#include "Online/Backends/SplatPcServer/Net/SocketLayer.hpp"
#include "Utils/Binary.hpp"

#include <algorithm>
#include <chrono>
#include <climits>
#include <cstring>

namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Net {

namespace IoDetail {

using Utils::ReadBe32;
using Utils::WriteBe32;

bool IsNncsProbe(const uint8_t* Data, size_t Length) {
    if (!Data || Length < 16u) return false;
    const uint32_t Kind = ReadBe32(Data);
    return (Kind >= 1u && Kind <= 5u) || (Kind >= 101u && Kind <= 103u);
}

bool IsNncsWarmupProbe(const uint8_t* Data, size_t Length) {
    return Data && Length == 16u && std::all_of(Data, Data + Length, [](uint8_t Byte) { return Byte == 0u; });
}

bool IsPiaDummyProbe(const uint8_t* Data, size_t Length) {
    return Data && Length >= 4u && ReadBe32(Data) == 0x32AB9864u;
}

void MaskNncsSender(uint8_t* Data, size_t Length, uint32_t LocalPid) {
    if (!LocalPid || !IsNncsProbe(Data, Length)) return;
    const SocketEndpoint Virtual = VirtualEndpointForPid(LocalPid);
    WriteBe32(Data + 4, Virtual.PortHost);
    WriteBe32(Data + 8, Virtual.AddressHost);
}

} // namespace IoDetail

bool SocketLayer::SendViaRouter(uint32_t ToPid, const uint8_t* Data, size_t Length) {
    std::lock_guard Lock(RouterMutex);
    return ActiveRouter && ActiveRouter->SendToPeer(ToPid, Data, Length);
}

bool SocketLayer::HandleVirtualNncsProbe(uint32_t Fd, const uint8_t* Data, size_t Length, const SocketEndpoint& Dest) {
    const uint32_t Kind = IoDetail::ReadBe32(Data);
    const SocketEndpoint Self =
        Rules.LocalPid() ? VirtualEndpointForPid(Rules.LocalPid()) : SocketEndpoint{LoopbackAddress, VirtualPortBase};
    const uint32_t OriginIp = (Kind == 2u && Rules.Nncs2Address() != 0u) ? Rules.Nncs2Address() : Dest.AddressHost;
    const SocketEndpoint ReplySrc =
        (Kind == 2u) ? SocketEndpoint{OriginIp, NncsPortAlt}
                     : ((Kind == 3u || Kind == 102u) ? SocketEndpoint{Dest.AddressHost, NncsPortAlt} : Dest);

    std::vector<uint8_t> Reply(16u, 0u);
    IoDetail::WriteBe32(Reply.data(), Kind);
    IoDetail::WriteBe32(Reply.data() + 4, Self.PortHost);
    IoDetail::WriteBe32(Reply.data() + 8, Self.AddressHost);
    IoDetail::WriteBe32(Reply.data() + 12, OriginIp);

    {
        std::lock_guard Lock(Mutex);
        Slot* Entry = FindLocked(Fd);
        if (!Entry || Entry->Inbox.size() >= MaxInboxPackets) return false;
        Entry->IsNncsSocket = true;
        Entry->Inbox.push_back({ReplySrc, std::move(Reply)});
    }
    InboxCv.notify_all();
    return true;
}

template <class Call> int SocketLayer::Transfer(uint32_t Fd, uint32_t Flags, uint32_t& OutGuestErr, Call&& Invoke) {
    int HostFlags = 0;
    if (!Cafe::NsysnetDetail::MessageFlags(Flags, HostFlags)) return Fail(SocketErr::Invalid, OutGuestErr);

    uint64_t Generation = 0;
    bool First = true;
    while (true) {
        std::unique_lock Lock(Mutex);
        Slot* Entry = FindLocked(Fd);
        if (!Entry || (!First && Entry->Generation != Generation)) return Fail(SocketErr::BadFd, OutGuestErr);
        Generation = Entry->Generation;
        First = false;

        const int Rc = Invoke(*Entry, HostFlags);
        if (Rc >= 0 || OutGuestErr != SocketErr::WouldBlock || Entry->Nonblocking ||
            (Flags & Cafe::NsysnetDetail::GuestMsgDontWait)) {
            return Rc;
        }
        InboxCv.wait_for(Lock, std::chrono::milliseconds(1), [&] {
            Slot* Current = FindLocked(Fd);
            return !Current || Current->Generation != Generation || !Current->Inbox.empty();
        });
    }
}

int SocketLayer::Send(uint32_t Fd, const uint8_t* Data, size_t Length, uint32_t Flags, uint32_t& OutGuestErr) {
    if (Length > INT_MAX) return Fail(SocketErr::Fault, OutGuestErr);

    return Transfer(Fd, Flags, OutGuestErr, [&](Slot& Entry, int HostFlags) {
        const int Rc = static_cast<int>(
            ::send(Entry.Handle, reinterpret_cast<const char*>(Data), static_cast<int>(Length), HostFlags));
        return Finish(Rc, OutGuestErr);
    });
}

int SocketLayer::Recv(uint32_t Fd, uint8_t* Data, size_t Capacity, uint32_t Flags, uint32_t& OutGuestErr) {
    if (Capacity > INT_MAX) return Fail(SocketErr::Fault, OutGuestErr);

    return Transfer(Fd, Flags, OutGuestErr, [&](Slot& Entry, int HostFlags) {
        const int Rc = static_cast<int>(
            ::recv(Entry.Handle, reinterpret_cast<char*>(Data), static_cast<int>(Capacity), HostFlags));
        return Finish(Rc, OutGuestErr);
    });
}

bool SocketLayer::MarkSlotFlags(uint32_t Fd, bool UsedVirtualRouter, bool IsNncsSocket) {
    std::lock_guard Lock(Mutex);
    Slot* Entry = FindLocked(Fd);
    if (!Entry) return false;
    if (UsedVirtualRouter) Entry->UsedVirtualRouter = true;
    if (IsNncsSocket) Entry->IsNncsSocket = true;
    return true;
}

bool SocketLayer::IsWarmupProbe(const uint8_t* Data, size_t Length, const SocketEndpoint& Dest, bool& OutIsNatWarmup) {
    OutIsNatWarmup = IoDetail::IsNncsWarmupProbe(Data, Length) && Rules.IsNncsWarmupEndpoint(Dest);
    const bool IsPiaDummy = IoDetail::IsPiaDummyProbe(Data, Length) && Rules.IsNncsPiaDummyEndpoint(Dest);
    return OutIsNatWarmup || IsPiaDummy;
}

void SocketLayer::MarkDirectSendFlags(Slot& Entry, const SocketEndpoint& Dest, const uint8_t* Data, size_t Length) {
    if (Rules.IsNncsEndpoint(Dest) && IoDetail::IsNncsProbe(Data, Length)) Entry.IsNncsSocket = true;
    if (Dest.AddressHost == Rules.ServerAddress() && NetPolicy::IsNexPrudpPacket(Data, Length))
        Entry.IsNexSocket = true;
}

int SocketLayer::SendTo(uint32_t Fd, const uint8_t* Data, size_t Length, uint32_t Flags, const SocketEndpoint& Dest,
                        uint32_t& OutGuestErr) {
    if (Length > INT_MAX) return Fail(SocketErr::Fault, OutGuestErr);

    if (const auto ToPid = PidFromVirtualEndpoint(Dest)) {
        if (!MarkSlotFlags(Fd, true, false)) return Fail(SocketErr::BadFd, OutGuestErr);
        if (!SendViaRouter(*ToPid, Data, Length)) return Fail(SocketErr::Blocked, OutGuestErr);
        OutGuestErr = SocketErr::Ok;
        return static_cast<int>(Length);
    }

    // nn::nex::NatCheck sends 16-byte all-zero probes to :33334; nn::pia sends a "Dummy" (32AB9864) probe to :33335.
    bool IsNatWarmup = false;
    const bool IsWarmup = IsWarmupProbe(Data, Length, Dest, IsNatWarmup);
    if (IsWarmup) {
        // Only mark the temporary NAT-check socket so the main PIA socket stays selectable for P2P router traffic.
        if (!MarkSlotFlags(Fd, false, IsNatWarmup)) return Fail(SocketErr::BadFd, OutGuestErr);
        OutGuestErr = SocketErr::Ok;
        return static_cast<int>(Length);
    }

    if (IoDetail::IsNncsProbe(Data, Length) && Rules.IsNncsEndpoint(Dest) && Rules.UseVirtualNncs()) {
        if (!HandleVirtualNncsProbe(Fd, Data, Length, Dest)) return Fail(SocketErr::BadFd, OutGuestErr);
        OutGuestErr = SocketErr::Ok;
        return static_cast<int>(Length);
    }

    if (!Rules.AllowDirectEndpoint(Dest)) return Fail(SocketErr::Blocked, OutGuestErr);

    sockaddr_in Address{};
    Address.sin_family = AF_INET;
    Address.sin_port = htons(Dest.PortHost);
    Address.sin_addr.s_addr = htonl(Dest.AddressHost);

    return Transfer(Fd, Flags, OutGuestErr, [&](Slot& Entry, int HostFlags) {
        MarkDirectSendFlags(Entry, Dest, Data, Length);

        const int Rc =
            static_cast<int>(::sendto(Entry.Handle, reinterpret_cast<const char*>(Data), static_cast<int>(Length),
                                      HostFlags, reinterpret_cast<sockaddr*>(&Address), sizeof(Address)));
        return Finish(Rc, OutGuestErr);
    });
}

int SocketLayer::RecvFrom(uint32_t Fd, uint8_t* Data, size_t Capacity, uint32_t Flags, SocketEndpoint* OutSrc,
                          uint32_t& OutGuestErr) {
    if (Capacity > INT_MAX) return Fail(SocketErr::Fault, OutGuestErr);

    sockaddr_in Source{};
    const bool Peek = (Flags & 2u) != 0u;
    return Transfer(Fd, Flags, OutGuestErr, [&](Slot& Entry, int HostFlags) {
        if (!Entry.Inbox.empty()) {
            const InboundDatagram& Front = Entry.Inbox.front();
            const int Copied = static_cast<int>(std::min(Capacity, Front.Data.size()));
            if (Copied > 0 && Data) std::memcpy(Data, Front.Data.data(), static_cast<size_t>(Copied));
            if (OutSrc) *OutSrc = Front.Src;
            if (!Peek) Entry.Inbox.pop_front();
            OutGuestErr = SocketErr::Ok;
            return Copied;
        }

#if defined(_WIN32)
        int Size = sizeof(Source);
#else
        socklen_t Size = sizeof(Source);
#endif
        const int Received =
            static_cast<int>(::recvfrom(Entry.Handle, reinterpret_cast<char*>(Data), static_cast<int>(Capacity),
                                        HostFlags, reinterpret_cast<sockaddr*>(&Source), &Size));
        Finish(Received, OutGuestErr);
        if (Received >= 0) {
            if (Entry.IsNncsSocket) IoDetail::MaskNncsSender(Data, static_cast<size_t>(Received), Rules.LocalPid());
            if (OutSrc) *OutSrc = {ntohl(Source.sin_addr.s_addr), ntohs(Source.sin_port)};
        }
        return Received;
    });
}

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Net
