#include "Online/Backends/SplatPcServer/Net/RouterClient.hpp"
#include "Utils/Binary.hpp"

#include <cstring>

namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Net {

namespace RouterProtoDetail {

constexpr size_t CtrlSize = 9u;
constexpr size_t RelayHeaderSize = 13u;

} // namespace RouterProtoDetail

SocketEndpoint VirtualEndpointForPid(uint32_t Pid) {
    const uint32_t Ip = MakeIpv4(10u, static_cast<uint8_t>((Pid >> 15) & 0xFFu),
                                 static_cast<uint8_t>((Pid >> 7) & 0xFFu), static_cast<uint8_t>(1u + (Pid & 0x7Fu)));
    const uint16_t Port = static_cast<uint16_t>(VirtualPortBase + ((Pid >> 23) & 0xFFu));
    return {Ip, Port};
}

std::optional<uint32_t> PidFromVirtualEndpoint(const SocketEndpoint& Endpoint) {
    if (Endpoint.PortHost < VirtualPortBase || Endpoint.PortHost >= VirtualPortBase + VirtualPortSpan)
        return std::nullopt;
    if (!IsVirtualIp(Endpoint.AddressHost)) return std::nullopt;

    const uint32_t Octet1 = (Endpoint.AddressHost >> 16) & 0xFFu;
    const uint32_t Octet2 = (Endpoint.AddressHost >> 8) & 0xFFu;
    const uint32_t Octet3 = Endpoint.AddressHost & 0xFFu;
    const uint32_t Pid =
        (uint32_t(Endpoint.PortHost - VirtualPortBase) << 23) | (Octet1 << 15) | (Octet2 << 7) | (Octet3 - 1u);
    if (Pid == 0u) return std::nullopt;
    return Pid;
}

bool IsVirtualIp(uint32_t AddressHost) {
    const uint32_t Last = AddressHost & 0xFFu;
    return (AddressHost >> 24) == 10u && Last >= 1u && Last <= 128u;
}

std::vector<uint8_t> EncodeRouterControl(uint8_t Type, uint32_t Pid) {
    std::vector<uint8_t> Packet(RouterProtoDetail::CtrlSize);
    std::memcpy(Packet.data(), RouterMagic.data(), RouterMagic.size());
    Packet[4] = Type;
    Utils::WriteBe32(Packet.data() + 5, Pid);
    return Packet;
}

std::vector<uint8_t> EncodeRouterRelayPeer(uint32_t FromPid, uint32_t ToPid, const uint8_t* Data, size_t Length) {
    std::vector<uint8_t> Packet(RouterProtoDetail::RelayHeaderSize + Length);
    std::memcpy(Packet.data(), RouterMagic.data(), RouterMagic.size());
    Packet[4] = RouterTypeRelayPeer;
    Utils::WriteBe32(Packet.data() + 5, FromPid);
    Utils::WriteBe32(Packet.data() + 9, ToPid);
    if (Length > 0u && Data) std::memcpy(Packet.data() + RouterProtoDetail::RelayHeaderSize, Data, Length);
    return Packet;
}

bool DecodeRouterPacket(const uint8_t* Data, size_t Size, DecodedRouterPacket& Out) {
    if (!Data || Size < RouterProtoDetail::CtrlSize) return false;
    if (std::memcmp(Data, RouterMagic.data(), RouterMagic.size()) != 0) return false;

    const uint8_t Type = Data[4];
    if (Type == RouterTypeAck || Type == RouterTypePing || Type == RouterTypeRegister) {
        Out = {Type, Utils::ReadBe32(Data + 5), 0u, nullptr, 0u};
        return true;
    }
    if ((Type == RouterTypeRelayPeer || Type == RouterTypeRelayRoom) && Size >= RouterProtoDetail::RelayHeaderSize) {
        Out = {Type, Utils::ReadBe32(Data + 5), Utils::ReadBe32(Data + 9), Data + RouterProtoDetail::RelayHeaderSize,
               Size - RouterProtoDetail::RelayHeaderSize};
        return true;
    }
    return false;
}

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Net
