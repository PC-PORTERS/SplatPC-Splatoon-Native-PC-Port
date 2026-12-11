#pragma once

// Strict full-router confinement of the guest: direct P2P is forbidden.
//
// Real host UDP/TCP packets may only reach the NEX server itself (and configured NNCS ports
// when external NAT checks are used). All peer traffic uses 10.x.y.z virtual endpoints
// tunnelled through SplatPc-Server's SPRT UDP router.

#include "Online/Backends/OnlineBackend.hpp"
#include "Online/Backends/SplatPcServer/Net/RouterClient.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Net {

inline constexpr uint32_t LoopbackAddress = MakeIpv4(127, 0, 0, 1);
inline constexpr uint32_t VirtualNncs1Address = MakeIpv4(10, 255, 255, 251);
inline constexpr uint32_t VirtualNncs2Address = MakeIpv4(10, 255, 255, 252);
inline constexpr uint16_t NncsPortPrimary = 10025u;
inline constexpr uint16_t NncsPortAlt = 10125u;
inline constexpr uint16_t NncsPortWarmup = 33334u;
inline constexpr uint16_t NncsPortPiaDummy = 33335u;

class NetPolicy {
public:
    struct Options {
        bool Online{false};
        uint32_t LocalPid{0};
        uint32_t ServerAddress{0};
        uint16_t ServerPort{0};
        uint16_t RouterPort{0};
        uint32_t Nncs1Address{0};
        uint32_t Nncs2Address{0};
        bool UseVirtualNncs{true};
        std::vector<std::pair<std::string, uint32_t>> Names;
    };

    explicit NetPolicy(Options Config);

    bool IsOnline() const { return Config.Online; }
    uint32_t LocalPid() const { return Config.LocalPid; }
    uint32_t ServerAddress() const { return Config.ServerAddress; }
    uint16_t ServerPort() const { return Config.ServerPort; }
    uint16_t RouterPort() const { return Config.RouterPort; }
    bool UseVirtualNncs() const { return Config.UseVirtualNncs; }
    uint32_t Nncs1Address() const { return Config.Nncs1Address; }
    uint32_t Nncs2Address() const { return Config.Nncs2Address; }

    bool AllowDirectEndpoint(const SocketEndpoint& Dest) const;
    bool AllowDestination(uint32_t Address) const;
    bool IsNncsEndpoint(const SocketEndpoint& Dest) const;
    bool IsNncsWarmupEndpoint(const SocketEndpoint& Dest) const;
    bool IsNncsPiaDummyEndpoint(const SocketEndpoint& Dest) const;
    uint32_t BindAddress(uint32_t Requested) const;
    std::optional<uint32_t> Resolve(const std::string& Name) const;

    static bool IsLoopback(uint32_t Address) { return (Address >> 24) == 127u; }
    static bool IsNexPrudpPacket(const uint8_t* Data, size_t Length) {
        return Data && Length >= 2u && Data[0] == 0xEAu && Data[1] == 0xD0u;
    }
    static bool ParseIpv4(const std::string& Text, uint32_t& Out);

private:
    bool IsNncsAddress(uint32_t Address) const;

    Options Config;
};

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Net
