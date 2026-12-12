#include "Online/Backends/SplatPcServer/Net/RouterClient.hpp"
#include "Utils.hpp"

#include <chrono>

namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Net {

namespace RouterDetail {

constexpr size_t MaxDatagram = 2048u;
constexpr auto RegisterRetryInterval = std::chrono::milliseconds(500);

bool PollReadable(HostSocket Handle) {
    fd_set ReadSet;
    FD_ZERO(&ReadSet);
    FD_SET(Handle, &ReadSet);
    timeval Wait{};
    Wait.tv_usec = 50000;
#if defined(_WIN32)
    const int Ready = ::select(0, &ReadSet, nullptr, nullptr, &Wait);
#else
    const int Ready = ::select(static_cast<int>(Handle) + 1, &ReadSet, nullptr, nullptr, &Wait);
#endif
    return Ready > 0;
}

} // namespace RouterDetail

RouterClient::RouterClient(std::chrono::milliseconds Interval) : PingInterval(Interval) {}

RouterClient::~RouterClient() {
    Stop();
}

bool RouterClient::Start(uint32_t Pid, uint32_t ServerAddr, uint16_t Port, PacketCallback Callback,
                         std::string& OutError) {
    Stop();
    OutError.clear();

    if (!Pid || !ServerAddr || !Port) {
        OutError = "Invalid router target endpoint.";
        return false;
    }

    EnsureSocketLibrary();
    const HostSocket Handle = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (Handle == InvalidHostSocket) {
        OutError = "Cannot create UDP router socket.";
        return false;
    }

    if (!SetNonBlocking(Handle)) {
        CloseHostSocket(Handle);
        OutError = "Cannot configure UDP router socket.";
        return false;
    }
    IgnoreUdpIcmpErrors(Handle);

    sockaddr_in Local{};
    Local.sin_family = AF_INET;
    Local.sin_addr.s_addr = htonl((ServerAddr >> 24) == 127u ? MakeIpv4(127, 0, 0, 1) : 0u);
    Local.sin_port = 0;
    if (::bind(Handle, reinterpret_cast<sockaddr*>(&Local), sizeof(Local)) != 0) {
        CloseHostSocket(Handle);
        OutError = "Cannot bind UDP router socket.";
        return false;
    }

    LocalPid = Pid;
    ServerAddress = ServerAddr;
    RouterPort = Port;
    OnPacket = std::move(Callback);
    Socket = Handle;
    StopRequested.store(false, std::memory_order_release);
    Registered.store(false, std::memory_order_release);
    LastReply = std::chrono::steady_clock::now();

    const std::vector<uint8_t> Reg = EncodeRouterControl(RouterTypeRegister, LocalPid);
    SendRaw(Reg.data(), Reg.size());

    Worker = std::thread([this] { ReceiveLoop(); });
    return true;
}

void RouterClient::Stop() {
    StopRequested.store(true, std::memory_order_release);
    {
        std::lock_guard Lock(StateMutex);
        if (Socket != InvalidHostSocket) {
            CloseHostSocket(Socket);
            Socket = InvalidHostSocket;
        }
    }
    AckCv.notify_all();
    if (Worker.joinable()) Worker.join();
    Registered.store(false, std::memory_order_release);
}

bool RouterClient::WaitRegistered(std::chrono::milliseconds Timeout, std::string& OutError) {
    std::unique_lock Lock(StateMutex);
    const bool Ok = AckCv.wait_for(Lock, Timeout, [this] {
        return Registered.load(std::memory_order_acquire) || StopRequested.load(std::memory_order_acquire);
    });
    if (Ok && Registered.load(std::memory_order_acquire)) return true;

    OutError = "UDP router did not answer (check that router_enabled=true and UDP port " + std::to_string(RouterPort) +
               " is open).";
    return false;
}

bool RouterClient::SendToPeer(uint32_t ToPid, const uint8_t* Data, size_t Length) {
    if (!Registered.load(std::memory_order_acquire) || !ToPid || ToPid == LocalPid) return false;
    const std::vector<uint8_t> Packet = EncodeRouterRelayPeer(LocalPid, ToPid, Data, Length);
    return SendRaw(Packet.data(), Packet.size());
}

bool RouterClient::SendRaw(const uint8_t* Data, size_t Length) {
    std::lock_guard Lock(SendMutex);
    if (Socket == InvalidHostSocket) return false;

    sockaddr_in Dest{};
    Dest.sin_family = AF_INET;
    Dest.sin_port = htons(RouterPort);
    Dest.sin_addr.s_addr = htonl(ServerAddress);

    const int Sent = static_cast<int>(::sendto(Socket, reinterpret_cast<const char*>(Data), static_cast<int>(Length), 0,
                                               reinterpret_cast<sockaddr*>(&Dest), sizeof(Dest)));
    return Sent == static_cast<int>(Length);
}

void RouterClient::DrainDatagrams(HostSocket Handle, uint8_t* Buffer, size_t Capacity) {
    while (!StopRequested.load(std::memory_order_acquire)) {
        sockaddr_in Src{};
#if defined(_WIN32)
        int Size = int(sizeof(Src));
#else
        socklen_t Size = socklen_t(sizeof(Src));
#endif
        const int Received =
            static_cast<int>(::recvfrom(Handle, reinterpret_cast<char*>(Buffer), static_cast<int>(Capacity), 0,
                                        reinterpret_cast<sockaddr*>(&Src), &Size));
        if (Received <= 0) break;

        if (!IsFromRouter(Src)) continue;

        DecodedRouterPacket Packet{};
        if (!DecodeRouterPacket(Buffer, static_cast<size_t>(Received), Packet)) continue;

        HandleRouterPacket(Packet);
    }
}

bool RouterClient::IsFromRouter(const sockaddr_in& Src) const {
    return ntohl(Src.sin_addr.s_addr) == ServerAddress && ntohs(Src.sin_port) == RouterPort;
}

void RouterClient::HandleRouterPacket(const DecodedRouterPacket& Packet) {
    switch (Packet.Type) {
    case RouterTypeAck:
        if (Packet.FirstId == LocalPid) HandleRouterAck();
        break;
    case RouterTypePing:
        if (Packet.FirstId == LocalPid) LastReply = std::chrono::steady_clock::now();
        break;
    case RouterTypeRelayPeer: HandleRelayPeer(Packet); break;
    default: break;
    }
}

void RouterClient::HandleRouterAck() {
    LastReply = std::chrono::steady_clock::now();
    if (!Registered.exchange(true, std::memory_order_acq_rel)) {
        Utils::TraceLog(Utils::LogLevel::Info, "online", "UDP router registered (pid %08x)", LocalPid);
        AckCv.notify_all();
    }
}

void RouterClient::HandleRelayPeer(const DecodedRouterPacket& Packet) {
    if (Packet.SecondId == LocalPid && Packet.FirstId != 0u && OnPacket)
        OnPacket(VirtualEndpointForPid(Packet.FirstId), Packet.Payload, Packet.PayloadSize);
}

void RouterClient::SendRegistrationOrPing(std::chrono::steady_clock::time_point& LastSent) {
    const auto Now = std::chrono::steady_clock::now();
    // Three unanswered pings means the router lost us (restart, NAT remap): drop the
    // registration so the retry loop below re-registers instead of pinging into the void.
    if (Registered.load(std::memory_order_acquire) && Now - LastReply >= PingInterval * 3) {
        Registered.store(false, std::memory_order_release);
        Utils::TraceLog(Utils::LogLevel::Warning, "online", "UDP router unresponsive, re-registering (pid %08x)",
                        LocalPid);
    }
    if (!Registered.load(std::memory_order_acquire)) {
        if (Now - LastSent >= RouterDetail::RegisterRetryInterval) {
            const auto Reg = EncodeRouterControl(RouterTypeRegister, LocalPid);
            SendRaw(Reg.data(), Reg.size());
            LastSent = Now;
        }
    } else if (Now - LastSent >= PingInterval) {
        const auto Ping = EncodeRouterControl(RouterTypePing, LocalPid);
        SendRaw(Ping.data(), Ping.size());
        LastSent = Now;
    }
}

void RouterClient::ReceiveLoop() {
    auto LastSent = std::chrono::steady_clock::now();
    std::array<uint8_t, RouterDetail::MaxDatagram> Buffer{};
    while (!StopRequested.load(std::memory_order_acquire)) {
        const HostSocket Handle = Socket;
        if (Handle == InvalidHostSocket) break;
        const bool Ready = RouterDetail::PollReadable(Handle);
        if (StopRequested.load(std::memory_order_acquire)) break;
        if (Ready) DrainDatagrams(Handle, Buffer.data(), Buffer.size());
        SendRegistrationOrPing(LastSent);
    }
}

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Net
