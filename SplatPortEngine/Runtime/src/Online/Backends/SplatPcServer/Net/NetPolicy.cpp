#include "Online/Backends/SplatPcServer/Net/NetPolicy.hpp"
#include "Utils.hpp"

namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Net {

NetPolicy::NetPolicy(Options Settings) : Config(std::move(Settings)) {
    for (auto& [Name, Address] : Config.Names) Name = Utils::ToLower(Name);
}

bool NetPolicy::IsNncsAddress(uint32_t Address) const {
    return (Config.Nncs1Address != 0u && Address == Config.Nncs1Address) ||
           (Config.Nncs2Address != 0u && Address == Config.Nncs2Address);
}

bool NetPolicy::IsNncsEndpoint(const SocketEndpoint& Dest) const {
    if (Dest.PortHost != NncsPortPrimary && Dest.PortHost != NncsPortAlt) return false;
    return IsNncsAddress(Dest.AddressHost);
}

bool NetPolicy::IsNncsWarmupEndpoint(const SocketEndpoint& Dest) const {
    return Dest.PortHost == NncsPortWarmup && IsNncsAddress(Dest.AddressHost);
}

bool NetPolicy::IsNncsPiaDummyEndpoint(const SocketEndpoint& Dest) const {
    return Dest.PortHost == NncsPortPiaDummy && IsNncsAddress(Dest.AddressHost);
}

bool NetPolicy::AllowDirectEndpoint(const SocketEndpoint& Dest) const {
    if (Dest.AddressHost == Config.ServerAddress && Config.ServerAddress != 0u) {
        if (Config.ServerPort == 0u || Dest.PortHost == Config.ServerPort ||
            Dest.PortHost == static_cast<uint16_t>(Config.ServerPort + 1u) ||
            (Config.RouterPort != 0u && Dest.PortHost == Config.RouterPort)) {
            return true;
        }
    }
    if (!Config.UseVirtualNncs && IsNncsEndpoint(Dest)) return true;
    return false;
}

bool NetPolicy::AllowDestination(uint32_t Address) const {
    return Config.ServerAddress != 0u && Address == Config.ServerAddress;
}

uint32_t NetPolicy::BindAddress(uint32_t Requested) const {
    if (!Config.Online) return IsLoopback(Requested) ? Requested : LoopbackAddress;
    // Virtual overlay IPs do not exist on host NICs; bind INADDR_ANY on the host socket.
    return IsVirtualIp(Requested) ? 0u : Requested;
}

std::optional<uint32_t> NetPolicy::Resolve(const std::string& Name) const {
    const std::string Key = Utils::ToLower(Name);
    for (const auto& [EntryName, Address] : Config.Names) {
        if (EntryName == Key) return Address;
    }

    uint32_t Literal = 0;
    if (ParseIpv4(Name, Literal) && (AllowDestination(Literal) || (!Config.Online && IsLoopback(Literal))))
        return Literal;
    return std::nullopt;
}

bool NetPolicy::ParseIpv4(const std::string& Text, uint32_t& Out) {
    uint32_t Parts[4]{};
    uint32_t Count = 0;
    uint32_t Value = 0;
    uint32_t Digits = 0;

    for (const char Ch : Text) {
        if (Ch >= '0' && Ch <= '9') {
            Value = Value * 10u + static_cast<uint32_t>(Ch - '0');
            if (++Digits > 3u || Value > 255u) return false;
        } else if (Ch == '.' && Digits > 0 && Count < 3u) {
            Parts[Count++] = Value;
            Value = 0;
            Digits = 0;
        } else {
            return false;
        }
    }

    if (Count != 3u || Digits == 0) return false;
    Parts[3] = Value;
    Out = (Parts[0] << 24) | (Parts[1] << 16) | (Parts[2] << 8) | Parts[3];
    return true;
}

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Net
