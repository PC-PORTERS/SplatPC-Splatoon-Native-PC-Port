#include "Online/Backends/SplatPcServer/Net/NetPlatform.hpp"
#include "Online/Backends/SplatPcServer/Net/NetPolicy.hpp"
#include "Online/Backends/SplatPcServer/Net/RouterClient.hpp"
#include "Online/Backends/SplatPcServer/Net/SocketLayer.hpp"
#include "Online/Backends/SplatPcServer/SplatPcServerBackend.hpp"
#include "Online/OnlineBackendRegistry.hpp"
#include "Online/OnlineManager.hpp"
#include "Online/OnlineSettings.hpp"

#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <string>
#include <thread>

namespace SplatPortEngine::Tests {

namespace RouterTestsDetail {

namespace Net = Runtime::Online::Backends::SplatPcServer::Net;

class MockSprtServer {
public:
    explicit MockSprtServer(uint32_t PeerPid) : PeerPid(PeerPid) {
        Net::EnsureSocketLibrary();
        Sock = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        REQUIRE(Sock != Net::InvalidHostSocket);

        sockaddr_in Addr{};
        Addr.sin_family = AF_INET;
        Addr.sin_addr.s_addr = htonl(Net::LoopbackAddress);
        Addr.sin_port = 0;
        REQUIRE(::bind(Sock, reinterpret_cast<sockaddr*>(&Addr), sizeof(Addr)) == 0);

#if defined(_WIN32)
        int Len = sizeof(Addr);
#else
        socklen_t Len = sizeof(Addr);
#endif
        REQUIRE(::getsockname(Sock, reinterpret_cast<sockaddr*>(&Addr), &Len) == 0);
        BoundPort = ntohs(Addr.sin_port);
        Worker = std::thread([this] { Run(); });
    }

    ~MockSprtServer() {
        Stop.store(true);
        if (Sock != Net::InvalidHostSocket) {
            Net::CloseHostSocket(Sock);
            Sock = Net::InvalidHostSocket;
        }
        if (Worker.joinable()) Worker.join();
    }

    uint16_t Port() const { return BoundPort; }
    bool SawRelay() const { return Relayed.load(); }
    int Registers() const { return RegisterCount.load(); }
    void SetAnswerPing(bool Answer) { AnswerPing.store(Answer); }

private:
    void Run() {
        Net::SetNonBlocking(Sock);
        uint8_t Buf[2048]{};
        while (!Stop.load()) {
            sockaddr_in Src{};
#if defined(_WIN32)
            int Len = sizeof(Src);
#else
            socklen_t Len = sizeof(Src);
#endif
            const int N = static_cast<int>(::recvfrom(Sock, reinterpret_cast<char*>(Buf), sizeof(Buf), 0,
                                                      reinterpret_cast<sockaddr*>(&Src), &Len));
            if (N <= 0) {
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
                continue;
            }
            Net::DecodedRouterPacket Pkt{};
            if (!Net::DecodeRouterPacket(Buf, static_cast<size_t>(N), Pkt)) continue;

            if (Pkt.Type == Net::RouterTypeRegister) {
                RegisterCount.fetch_add(1);
                const auto Ack = Net::EncodeRouterControl(Net::RouterTypeAck, Pkt.FirstId);
                ::sendto(Sock, reinterpret_cast<const char*>(Ack.data()), static_cast<int>(Ack.size()), 0,
                         reinterpret_cast<sockaddr*>(&Src), Len);
            } else if (Pkt.Type == Net::RouterTypePing) {
                if (!AnswerPing.load()) continue;
                const auto Pong = Net::EncodeRouterControl(Net::RouterTypePing, Pkt.FirstId);
                ::sendto(Sock, reinterpret_cast<const char*>(Pong.data()), static_cast<int>(Pong.size()), 0,
                         reinterpret_cast<sockaddr*>(&Src), Len);
            } else if (Pkt.Type == Net::RouterTypeRelayPeer && Pkt.SecondId == PeerPid) {
                Relayed.store(true);
                const uint8_t Pong[] = {'P', 'O', 'N', 'G'};
                const auto Reply = Net::EncodeRouterRelayPeer(PeerPid, Pkt.FirstId, Pong, sizeof(Pong));
                ::sendto(Sock, reinterpret_cast<const char*>(Reply.data()), static_cast<int>(Reply.size()), 0,
                         reinterpret_cast<sockaddr*>(&Src), Len);
            }
        }
    }

    uint32_t PeerPid{0};
    Net::HostSocket Sock{Net::InvalidHostSocket};
    uint16_t BoundPort{0};
    std::atomic<bool> Stop{false};
    std::atomic<bool> Relayed{false};
    std::atomic<bool> AnswerPing{true};
    std::atomic<int> RegisterCount{0};
    std::thread Worker;
};

struct ScopedTempDir {
    std::filesystem::path Root;

    explicit ScopedTempDir(const char* Name) : Root(std::filesystem::temp_directory_path() / Name) {
        std::error_code Ec;
        std::filesystem::remove_all(Root, Ec);
        std::filesystem::create_directories(Root, Ec);
    }

    ~ScopedTempDir() {
        Runtime::Online::OnlineManager::ResetForTests();
        Runtime::Online::OnlineBackendRegistry::Instance().ClearForTests();
        std::error_code Ec;
        std::filesystem::remove_all(Root, Ec);
    }
};

} // namespace RouterTestsDetail

TEST_CASE("SplatPcServer VirtualEndpoint is bijective and SPRT framing round-trips", "[online][splatpc-server]") {
    using namespace RouterTestsDetail::Net;

    for (const uint32_t Pid : {1u, 0x10000000u, 0x5EEA2491u, 0x7FFFFFFFu}) {
        const auto Ep = VirtualEndpointForPid(Pid);
        REQUIRE(IsVirtualIp(Ep.AddressHost));
        REQUIRE(PidFromVirtualEndpoint(Ep) == Pid);
    }
    REQUIRE_FALSE(PidFromVirtualEndpoint({MakeIpv4(203, 0, 113, 10), 10000u}).has_value());
    REQUIRE_FALSE(PidFromVirtualEndpoint({MakeIpv4(10, 0, 0, 0), 10000u}).has_value());
    REQUIRE_FALSE(PidFromVirtualEndpoint({MakeIpv4(10, 0, 0, 1), 9999u}).has_value());

    const uint8_t Payload[] = {'H', 'E', 'L', 'L', 'O'};
    const auto Wire = EncodeRouterRelayPeer(0x11223344u, 0x55667788u, Payload, sizeof(Payload));
    DecodedRouterPacket Pkt{};
    REQUIRE(DecodeRouterPacket(Wire.data(), Wire.size(), Pkt));
    REQUIRE(Pkt.Type == RouterTypeRelayPeer);
    REQUIRE(Pkt.FirstId == 0x11223344u);
    REQUIRE(Pkt.SecondId == 0x55667788u);
    REQUIRE(Pkt.PayloadSize == sizeof(Payload));
    REQUIRE(std::memcmp(Pkt.Payload, Payload, sizeof(Payload)) == 0);
}

TEST_CASE("SplatPcServer SocketLayer blocks direct P2P and tunnels peer + NNCS traffic over SPRT",
          "[online][splatpc-server]") {
    using namespace RouterTestsDetail::Net;

    constexpr uint32_t LocalPid = 0x5EEA2491u;
    constexpr uint32_t PeerPid = 0x5EEA2492u;
    RouterTestsDetail::MockSprtServer Mock(PeerPid);

    NetPolicy::Options Opts;
    Opts.Online = true;
    Opts.LocalPid = LocalPid;
    Opts.ServerAddress = LoopbackAddress;
    Opts.ServerPort = Mock.Port();
    Opts.RouterPort = Mock.Port();
    Opts.UseVirtualNncs = true;
    Opts.Nncs1Address = VirtualNncs1Address;
    Opts.Nncs2Address = VirtualNncs2Address;
    Opts.Names = {{"nncs1.app.nintendowifi.net", VirtualNncs1Address},
                  {"nncs2.app.nintendowifi.net", VirtualNncs2Address}};

    SocketLayer Sockets(Opts);
    RouterClient Router;
    std::string Err;
    REQUIRE(Router.Start(
        LocalPid, LoopbackAddress, Mock.Port(),
        [&](const Runtime::Online::Backends::SocketEndpoint& Src, const uint8_t* Data, size_t Size) {
            Sockets.DeliverFromRouter(Src, Data, Size);
        },
        Err));
    REQUIRE(Router.WaitRegistered(std::chrono::seconds(2), Err));
    Sockets.SetRouter(&Router);

    uint32_t GuestErr = 0u;
    const int Fd = Sockets.Socket(AF_INET, SOCK_DGRAM, 0, GuestErr);
    REQUIRE(Fd >= 0);
    REQUIRE(Sockets.Bind(uint32_t(Fd), {0u, 0u}, GuestErr) == 0);

    Runtime::Online::Backends::SocketEndpoint LocalEp{};
    const auto LocalVirtual = VirtualEndpointForPid(LocalPid);
    REQUIRE(Sockets.GetSockName(uint32_t(Fd), LocalEp, GuestErr) == 0);
    REQUIRE(LocalEp.AddressHost == LocalVirtual.AddressHost);
    REQUIRE(LocalEp.PortHost == LocalVirtual.PortHost);

    // Direct P2P must be blocked.
    const uint8_t Ping[] = {'P', 'I', 'N', 'G'};
    REQUIRE(Sockets.SendTo(uint32_t(Fd), Ping, sizeof(Ping), 0u, {MakeIpv4(203, 0, 113, 50), 12345u}, GuestErr) < 0);
    REQUIRE(GuestErr == Runtime::Online::Backends::SocketErr::Blocked);

    // Peer virtual endpoint goes through SPRT router and comes back via Select + RecvFrom.
    REQUIRE(Sockets.SendTo(uint32_t(Fd), Ping, sizeof(Ping), 0u, VirtualEndpointForPid(PeerPid), GuestErr) == 4);
    uint32_t ReadBits = 1u << Fd, WriteBits = 0u, ExceptBits = 0u;
    REQUIRE(Sockets.Select(Fd + 1, ReadBits, WriteBits, ExceptBits, 1'000'000, GuestErr) == 1);
    REQUIRE(Mock.SawRelay());

    uint8_t Buf[16]{};
    Runtime::Online::Backends::SocketEndpoint Src{};
    REQUIRE(Sockets.RecvFrom(uint32_t(Fd), Buf, sizeof(Buf), 0u, &Src, GuestErr) == 4);
    REQUIRE(Src.AddressHost == VirtualEndpointForPid(PeerPid).AddressHost);
    REQUIRE(Src.PortHost == VirtualEndpointForPid(PeerPid).PortHost);
    REQUIRE(std::string(reinterpret_cast<const char*>(Buf), 4u) == "PONG");

    // Virtual NNCS answers with our virtual endpoint instead of leaking any host IP.
    uint8_t Probe[16]{};
    Probe[3] = 1u;
    REQUIRE(Sockets.SendTo(uint32_t(Fd), Probe, sizeof(Probe), 0u, {VirtualNncs1Address, NncsPortPrimary}, GuestErr) ==
            16);
    REQUIRE(Sockets.RecvFrom(uint32_t(Fd), Buf, sizeof(Buf), 0u, &Src, GuestErr) == 16);
    const uint32_t ReportedIp =
        (uint32_t(Buf[8]) << 24) | (uint32_t(Buf[9]) << 16) | (uint32_t(Buf[10]) << 8) | Buf[11];
    REQUIRE(ReportedIp == LocalVirtual.AddressHost);

    Sockets.SetRouter(nullptr);
    Router.Stop();
}

TEST_CASE("SplatPcServer RouterClient re-registers when the router stops answering pings", "[online][splatpc-server]") {
    using namespace RouterTestsDetail::Net;

    RouterTestsDetail::MockSprtServer Mock(0x5EEA2492u);
    RouterClient Router(std::chrono::milliseconds(200));
    std::string Err;
    REQUIRE(Router.Start(
        0x5EEA2491u, LoopbackAddress, Mock.Port(),
        [](const Runtime::Online::Backends::SocketEndpoint&, const uint8_t*, size_t) {}, Err));
    REQUIRE(Router.WaitRegistered(std::chrono::seconds(2), Err));
    const int RegistersBefore = Mock.Registers();
    REQUIRE(RegistersBefore >= 1);

    // Router lost our peer entry (e.g. it restarted): it ignores pings but would
    // accept a fresh registration. The client must notice and re-register on its own.
    Mock.SetAnswerPing(false);
    const auto Deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (std::chrono::steady_clock::now() < Deadline && Mock.Registers() <= RegistersBefore)
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    REQUIRE(Mock.Registers() > RegistersBefore);
    REQUIRE(Router.WaitRegistered(std::chrono::seconds(2), Err));

    Router.Stop();
}

} // namespace SplatPortEngine::Tests
