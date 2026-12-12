#include "Cafe/Nsysnet/SocketAbi.hpp"
#include "Online/Backends/SplatPcServer/Net/SocketLayer.hpp"

#include <cstring>

namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Net {

SocketLayer::SocketLayer(NetPolicy::Options Options) : Rules(std::move(Options)) {}

SocketLayer::~SocketLayer() {
    SetRouter(nullptr);
    CloseAll();
}

void SocketLayer::SetRouter(RouterClient* Router) {
    std::lock_guard Lock(RouterMutex);
    ActiveRouter = Router;
}

void SocketLayer::CloseAll() {
    {
        std::lock_guard Lock(Mutex);
        for (Slot& Entry : Slots) {
            if (Entry.Handle != InvalidHostSocket) CloseHostSocket(Entry.Handle);
            Entry.Handle = InvalidHostSocket;
            Entry.Type = 0;
            Entry.IsBound = false;
            Entry.IsNexSocket = false;
            Entry.IsNncsSocket = false;
            Entry.UsedVirtualRouter = false;
            Entry.BoundPort = 0;
            Entry.Inbox.clear();
            ++Entry.Generation;
        }
    }
    InboxCv.notify_all();
}

SocketLayer::Slot* SocketLayer::FindLocked(uint32_t Fd) {
    if (Fd >= static_cast<uint32_t>(SlotCount)) return nullptr;
    return Slots[Fd].Handle == InvalidHostSocket ? nullptr : &Slots[Fd];
}

int SocketLayer::Finish(int Rc, uint32_t& OutGuestErr) const {
    OutGuestErr = Rc < 0 ? Cafe::NsysnetDetail::SocketError(LastHostError()) : SocketErr::Ok;
    return Rc;
}

int SocketLayer::Fail(uint32_t GuestErr, uint32_t& OutGuestErr) const {
    OutGuestErr = GuestErr;
    return -1;
}

int SocketLayer::Socket(int Domain, int Type, int Protocol, uint32_t& OutGuestErr) {
    if (Domain != AF_INET) return Fail(SocketErr::Family, OutGuestErr);

    EnsureSocketLibrary();
    std::lock_guard Lock(Mutex);

    const HostSocket Handle = ::socket(Domain, Type, Protocol);
    if (Handle == InvalidHostSocket) return Finish(-1, OutGuestErr);

    // Blocking behaviour is emulated in software so that close() and select() stay responsive.
    if (!SetNonBlocking(Handle)) {
        const int Rc = Finish(-1, OutGuestErr);
        CloseHostSocket(Handle);
        return Rc;
    }

    for (int Fd = 0; Fd < SlotCount; ++Fd) {
        if (Slots[Fd].Handle != InvalidHostSocket) continue;

        Slots[Fd].Handle = Handle;
        Slots[Fd].Type = Type;
        Slots[Fd].Nonblocking = false;
        Slots[Fd].IsBound = false;
        Slots[Fd].IsNexSocket = false;
        Slots[Fd].IsNncsSocket = false;
        Slots[Fd].UsedVirtualRouter = false;
        Slots[Fd].BoundPort = 0;
        Slots[Fd].Inbox.clear();
        ++Slots[Fd].Generation;
        if (Type == SOCK_DGRAM) IgnoreUdpIcmpErrors(Handle);

        OutGuestErr = SocketErr::Ok;
        return Fd;
    }

    CloseHostSocket(Handle);
    return Fail(SocketErr::Full, OutGuestErr);
}

int SocketLayer::Close(uint32_t Fd, uint32_t& OutGuestErr) {
    HostSocket Handle = InvalidHostSocket;
    {
        std::lock_guard Lock(Mutex);
        Slot* Entry = FindLocked(Fd);
        if (!Entry) return Fail(SocketErr::BadFd, OutGuestErr);

        Handle = Entry->Handle;
        Entry->Handle = InvalidHostSocket;
        Entry->Inbox.clear();
        ++Entry->Generation;
    }
    InboxCv.notify_all();
    return Finish(CloseHostSocket(Handle), OutGuestErr);
}

int SocketLayer::Bind(uint32_t Fd, const SocketEndpoint& Local, uint32_t& OutGuestErr) {
    sockaddr_in Address{};
    Address.sin_family = AF_INET;
    Address.sin_port = htons(Local.PortHost);
    Address.sin_addr.s_addr = htonl(Rules.BindAddress(Local.AddressHost));

    std::lock_guard Lock(Mutex);
    Slot* Entry = FindLocked(Fd);
    if (!Entry) return Fail(SocketErr::BadFd, OutGuestErr);

    const int Rc = ::bind(Entry->Handle, reinterpret_cast<sockaddr*>(&Address), sizeof(Address));
    if (Rc == 0) {
        Entry->IsBound = true;
        sockaddr_in Bound{};
#if defined(_WIN32)
        int Size = sizeof(Bound);
#else
        socklen_t Size = sizeof(Bound);
#endif
        if (::getsockname(Entry->Handle, reinterpret_cast<sockaddr*>(&Bound), &Size) == 0)
            Entry->BoundPort = ntohs(Bound.sin_port);
        else
            Entry->BoundPort = Local.PortHost;
    }
    return Finish(Rc, OutGuestErr);
}

int SocketLayer::Connect(uint32_t Fd, const SocketEndpoint& Remote, uint32_t& OutGuestErr) {
    if (!Rules.AllowDestination(Remote.AddressHost)) return Fail(SocketErr::Blocked, OutGuestErr);

    sockaddr_in Address{};
    Address.sin_family = AF_INET;
    Address.sin_port = htons(Remote.PortHost);
    Address.sin_addr.s_addr = htonl(Remote.AddressHost);

    std::lock_guard Lock(Mutex);
    Slot* Entry = FindLocked(Fd);
    if (!Entry) return Fail(SocketErr::BadFd, OutGuestErr);

    return Finish(::connect(Entry->Handle, reinterpret_cast<sockaddr*>(&Address), sizeof(Address)), OutGuestErr);
}

int SocketLayer::ShutdownSocket(uint32_t Fd, int How, uint32_t& OutGuestErr) {
    std::lock_guard Lock(Mutex);
    Slot* Entry = FindLocked(Fd);
    if (!Entry) return Fail(SocketErr::BadFd, OutGuestErr);

    return Finish(::shutdown(Entry->Handle, How), OutGuestErr);
}

int SocketLayer::GetSockName(uint32_t Fd, SocketEndpoint& OutLocal, uint32_t& OutGuestErr) {
    std::lock_guard Lock(Mutex);
    Slot* Entry = FindLocked(Fd);
    if (!Entry) return Fail(SocketErr::BadFd, OutGuestErr);

    sockaddr_in Address{};
#if defined(_WIN32)
    int Size = sizeof(Address);
#else
    socklen_t Size = sizeof(Address);
#endif
    const int Rc = ::getsockname(Entry->Handle, reinterpret_cast<sockaddr*>(&Address), &Size);
    if (Rc == 0) {
        uint32_t ReportedAddr = ntohl(Address.sin_addr.s_addr);
        uint16_t ReportedPort = ntohs(Address.sin_port);
        if (Rules.LocalPid() != 0u && Entry->Type == SOCK_DGRAM) {
            const SocketEndpoint Virtual = VirtualEndpointForPid(Rules.LocalPid());
            ReportedAddr = Virtual.AddressHost;
            ReportedPort = Virtual.PortHost;
        }
        OutLocal = {ReportedAddr, ReportedPort};
    }
    return Finish(Rc, OutGuestErr);
}

SocketLayer::Slot* SocketLayer::SelectRouterTargetLocked(bool IsNexPacket) {
    Slot* Best = nullptr;
    int BestScore = -1;
    for (Slot& Entry : Slots) {
        if (Entry.Handle == InvalidHostSocket || Entry.Type != SOCK_DGRAM) continue;
        if (!IsNexPacket && Entry.IsNncsSocket) continue;
        // Prefer IsNexSocket for PRUDP NAT probes and dedicated non-NEX sockets for PIA P2P datagrams.
        const int Score = (IsNexPacket ? (Entry.IsNexSocket ? 8 : 0) : (!Entry.IsNexSocket ? 16 : 0)) +
                          (Entry.UsedVirtualRouter ? 4 : 0) + (Entry.IsBound ? 2 : 0) + (Entry.BoundPort != 0u ? 1 : 0);
        if (Score > BestScore) {
            Best = &Entry;
            BestScore = Score;
        }
    }
    return Best;
}

void SocketLayer::DeliverFromRouter(const SocketEndpoint& Src, const uint8_t* Data, size_t Size) {
    if (!Data || Size == 0u) return;

    const bool IsNexPacket = NetPolicy::IsNexPrudpPacket(Data, Size);
    {
        std::lock_guard Lock(Mutex);
        Slot* Target = SelectRouterTargetLocked(IsNexPacket);
        if (!Target || Target->Inbox.size() >= MaxInboxPackets) return;
        Target->Inbox.push_back({Src, std::vector<uint8_t>(Data, Data + Size)});
    }
    InboxCv.notify_all();
}

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Net
