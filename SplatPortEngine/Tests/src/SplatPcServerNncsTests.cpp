#include "Cafe/Nsysnet/SocketAbi.hpp"
#include "Online/Backends/SplatPcServer/Net/NetPlatform.hpp"
#include "Online/Backends/SplatPcServer/Net/NetPolicy.hpp"
#include "Online/Backends/SplatPcServer/Net/SocketLayer.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstdint>

namespace SplatPortEngine::Tests {

namespace NncsTestsDetail {

namespace Net = Runtime::Online::Backends::SplatPcServer::Net;
namespace SocketErr = Runtime::Online::Backends::SocketErr;
using Runtime::Online::Backends::SocketEndpoint;

} // namespace NncsTestsDetail

TEST_CASE("SocketLayer swallows NNCS port-33334 zero warmup packets without blocking or replying",
          "[online][splatpc-server]") {
    using namespace NncsTestsDetail;

    Net::NetPolicy::Options Config{};
    Config.Online = true;
    Config.LocalPid = 0x10203040u;
    Config.ServerAddress = Net::MakeIpv4(10, 94, 235, 7);
    Config.ServerPort = 60000u;
    Config.Nncs1Address = Net::VirtualNncs1Address;
    Config.Nncs2Address = Net::VirtualNncs2Address;
    Config.UseVirtualNncs = true;

    Net::SocketLayer Sockets{Config};
    uint32_t GuestErr = 0u;
    const int Fd = Sockets.Socket(AF_INET, SOCK_DGRAM, 0, GuestErr);
    REQUIRE(Fd >= 0);
    REQUIRE(Sockets.Bind(uint32_t(Fd), {0u, 0u}, GuestErr) == 0);

    const uint8_t ZeroWarmup[16]{};
    for (int Attempt = 0; Attempt < 5; ++Attempt) {
        REQUIRE(Sockets.SendTo(uint32_t(Fd), ZeroWarmup, sizeof(ZeroWarmup), 0u,
                               {Net::VirtualNncs1Address, Net::NncsPortWarmup}, GuestErr) == 16);
        REQUIRE(GuestErr == SocketErr::Ok);
    }

    // Warmup datagrams are fire-and-forget and must not enqueue any virtual reply.
    uint32_t ReadBits = 1u << Fd;
    uint32_t WriteBits = 0u;
    uint32_t ExceptBits = 0u;
    REQUIRE(Sockets.Select(Fd + 1, ReadBits, WriteBits, ExceptBits, 0, GuestErr) == 0);

    // Non-zero payloads on port 33334 and arbitrary ports on the NNCS IP remain blocked.
    uint8_t NonZero[16]{};
    NonZero[0] = 1u;
    REQUIRE(Sockets.SendTo(uint32_t(Fd), NonZero, sizeof(NonZero), 0u, {Net::VirtualNncs1Address, Net::NncsPortWarmup},
                           GuestErr) < 0);
    REQUIRE(GuestErr == SocketErr::Blocked);
    REQUIRE(Sockets.SendTo(uint32_t(Fd), ZeroWarmup, sizeof(ZeroWarmup), 0u, {Net::VirtualNncs1Address, 33335u},
                           GuestErr) < 0);
    REQUIRE(GuestErr == SocketErr::Blocked);

    // Following NNCS NAT check probe 101 still succeeds normally on the same socket.
    uint8_t Probe101[16]{};
    Probe101[3] = 101u;
    REQUIRE(Sockets.SendTo(uint32_t(Fd), Probe101, sizeof(Probe101), 0u,
                           {Net::VirtualNncs1Address, Net::NncsPortPrimary}, GuestErr) == 16);

    SocketEndpoint Src{};
    uint8_t Reply[16]{};
    REQUIRE(Sockets.RecvFrom(uint32_t(Fd), Reply, sizeof(Reply), 0u, &Src, GuestErr) == 16);
    REQUIRE(Src.AddressHost == Net::VirtualNncs1Address);
    REQUIRE(Src.PortHost == Net::NncsPortPrimary);
}

TEST_CASE("SocketLayer swallows NNCS port-33335 PIA dummy packet and keeps socket selectable for peers",
          "[online][splatpc-server]") {
    using namespace NncsTestsDetail;

    Net::NetPolicy::Options Config{};
    Config.Online = true;
    Config.LocalPid = 0x10203040u;
    Config.ServerAddress = Net::MakeIpv4(10, 94, 235, 7);
    Config.ServerPort = 60000u;
    Config.Nncs1Address = Net::VirtualNncs1Address;
    Config.Nncs2Address = Net::VirtualNncs2Address;
    Config.UseVirtualNncs = true;

    Net::SocketLayer Sockets{Config};
    uint32_t GuestErr = 0u;
    const int Fd = Sockets.Socket(AF_INET, SOCK_DGRAM, 0, GuestErr);
    REQUIRE(Fd >= 0);
    REQUIRE(Sockets.Bind(uint32_t(Fd), {0u, 0u}, GuestErr) == 0);

    uint8_t PiaDummy[56]{};
    PiaDummy[0] = 0x32u;
    PiaDummy[1] = 0xABu;
    PiaDummy[2] = 0x98u;
    PiaDummy[3] = 0x64u;
    REQUIRE(Sockets.SendTo(uint32_t(Fd), PiaDummy, sizeof(PiaDummy), 0u,
                           {Net::VirtualNncs1Address, Net::NncsPortPiaDummy}, GuestErr) == 56);
    REQUIRE(GuestErr == SocketErr::Ok);

    uint32_t ReadBits = 1u << Fd;
    uint32_t WriteBits = 0u;
    uint32_t ExceptBits = 0u;
    REQUIRE(Sockets.Select(Fd + 1, ReadBits, WriteBits, ExceptBits, 0, GuestErr) == 0);

    // Non-PIA payloads on port 33335 and PIA payloads on unapproved ports remain blocked.
    const uint8_t OtherData[8]{1u, 2u, 3u, 4u};
    REQUIRE(Sockets.SendTo(uint32_t(Fd), OtherData, sizeof(OtherData), 0u,
                           {Net::VirtualNncs1Address, Net::NncsPortPiaDummy}, GuestErr) < 0);
    REQUIRE(GuestErr == SocketErr::Blocked);
    REQUIRE(Sockets.SendTo(uint32_t(Fd), PiaDummy, sizeof(PiaDummy), 0u, {Net::VirtualNncs1Address, 33336u}, GuestErr) <
            0);
    REQUIRE(GuestErr == SocketErr::Blocked);

    // Incoming router traffic must still land on this bound PIA socket.
    const SocketEndpoint PeerEp = Net::VirtualEndpointForPid(0x20304050u);
    const uint8_t PeerMsg[] = {'H', 'I'};
    Sockets.DeliverFromRouter(PeerEp, PeerMsg, sizeof(PeerMsg));

    ReadBits = 1u << Fd;
    REQUIRE(Sockets.Select(Fd + 1, ReadBits, WriteBits, ExceptBits, 0, GuestErr) == 1);
    SocketEndpoint Src{};
    uint8_t Buf[8]{};
    REQUIRE(Sockets.RecvFrom(uint32_t(Fd), Buf, sizeof(Buf), 0u, &Src, GuestErr) == 2);
    REQUIRE(Src.AddressHost == PeerEp.AddressHost);
    REQUIRE(Src.PortHost == PeerEp.PortHost);
}

TEST_CASE("SocketLayer routes PRUDP and PIA packets to their respective bound sockets", "[online][splatpc-server]") {
    using namespace NncsTestsDetail;

    Net::NetPolicy::Options Config{};
    Config.Online = true;
    Config.LocalPid = 0x10203040u;
    Config.ServerAddress = Net::LoopbackAddress;
    Config.ServerPort = 60000u;

    Net::SocketLayer Sockets{Config};
    uint32_t GuestErr = 0u;
    const int NexFd = Sockets.Socket(AF_INET, SOCK_DGRAM, 0, GuestErr);
    const int PiaFd = Sockets.Socket(AF_INET, SOCK_DGRAM, 0, GuestErr);
    REQUIRE(NexFd >= 0);
    REQUIRE(PiaFd >= 0);
    REQUIRE(Sockets.Bind(uint32_t(NexFd), {0u, 0u}, GuestErr) == 0);
    REQUIRE(Sockets.Bind(uint32_t(PiaFd), {0u, 0u}, GuestErr) == 0);

    // Mark NexFd as both IsNexSocket and UsedVirtualRouter (just as RequestProbeInitiationExt does).
    const uint8_t PrudpPkt[] = {0xEAu, 0xD0u, 0x01u, 0x00u};
    REQUIRE(Sockets.SendTo(uint32_t(NexFd), PrudpPkt, sizeof(PrudpPkt), 0u, {Net::LoopbackAddress, 60000u}, GuestErr) ==
            4);
    const SocketEndpoint PeerEp = Net::VirtualEndpointForPid(0x20304050u);
    Sockets.SendTo(uint32_t(NexFd), PrudpPkt, sizeof(PrudpPkt), 0u, PeerEp, GuestErr);

    const uint8_t PiaPkt[] = {0x32u, 0xABu, 0x98u, 0x64u, 0x01u, 0x05u};
    Sockets.DeliverFromRouter(PeerEp, PrudpPkt, sizeof(PrudpPkt));
    Sockets.DeliverFromRouter(PeerEp, PiaPkt, sizeof(PiaPkt));

    uint32_t ReadBits = (1u << NexFd) | (1u << PiaFd), WriteBits = 0u, ExceptBits = 0u;
    REQUIRE(Sockets.Select(PiaFd + 1, ReadBits, WriteBits, ExceptBits, 0, GuestErr) == 2);
    uint8_t Buf[16]{};
    SocketEndpoint Src{};
    REQUIRE(Sockets.RecvFrom(uint32_t(NexFd), Buf, sizeof(Buf), 0u, &Src, GuestErr) == 4);
    REQUIRE(Buf[0] == 0xEAu);
    REQUIRE(Sockets.RecvFrom(uint32_t(PiaFd), Buf, sizeof(Buf), 0u, &Src, GuestErr) == 6);
    REQUIRE(Buf[0] == 0x32u);
}

} // namespace SplatPortEngine::Tests
