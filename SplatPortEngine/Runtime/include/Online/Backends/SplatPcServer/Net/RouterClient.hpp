#pragma once

#include "Online/Backends/OnlineBackend.hpp"
#include "Online/Backends/SplatPcServer/Net/NetPlatform.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Net {

inline constexpr uint16_t VirtualPortBase = 10000u;
inline constexpr uint16_t VirtualPortSpan = 256u;

inline constexpr std::array<uint8_t, 4> RouterMagic{'S', 'P', 'R', 'T'};
inline constexpr uint8_t RouterTypeRegister = 0x01u;
inline constexpr uint8_t RouterTypeAck = 0x02u;
inline constexpr uint8_t RouterTypeRelayPeer = 0x03u;
inline constexpr uint8_t RouterTypeRelayRoom = 0x04u;
inline constexpr uint8_t RouterTypePing = 0x05u;

constexpr uint32_t MakeIpv4(uint8_t A, uint8_t B, uint8_t C, uint8_t D) {
    return (uint32_t(A) << 24) | (uint32_t(B) << 16) | (uint32_t(C) << 8) | D;
}

// Bijective 10.x.y.z:10000..10255 overlay endpoint per 31-bit PID (never .0 or .255).
SocketEndpoint VirtualEndpointForPid(uint32_t Pid);
std::optional<uint32_t> PidFromVirtualEndpoint(const SocketEndpoint& Endpoint);
bool IsVirtualIp(uint32_t AddressHost);

std::vector<uint8_t> EncodeRouterControl(uint8_t Type, uint32_t Pid);
std::vector<uint8_t> EncodeRouterRelayPeer(uint32_t FromPid, uint32_t ToPid, const uint8_t* Data, size_t Length);

struct DecodedRouterPacket {
    uint8_t Type{0};
    uint32_t FirstId{0};
    uint32_t SecondId{0};
    const uint8_t* Payload{nullptr};
    size_t PayloadSize{0};
};

bool DecodeRouterPacket(const uint8_t* Data, size_t Size, DecodedRouterPacket& Out);

// Maintains one UDP registration to SplatPc-Server's SPRT router and relays peer datagrams over it.
class RouterClient {
public:
    using PacketCallback = std::function<void(const SocketEndpoint& Src, const uint8_t* Data, size_t Size)>;

    explicit RouterClient(std::chrono::milliseconds PingInterval = std::chrono::seconds(10));
    ~RouterClient();

    RouterClient(const RouterClient&) = delete;
    RouterClient& operator=(const RouterClient&) = delete;

    bool Start(uint32_t LocalPid, uint32_t ServerAddressHost, uint16_t RouterPortHost, PacketCallback OnPacket,
               std::string& OutError);
    void Stop();

    bool WaitRegistered(std::chrono::milliseconds Timeout, std::string& OutError);
    bool IsRegistered() const { return Registered.load(std::memory_order_acquire); }

    bool SendToPeer(uint32_t ToPid, const uint8_t* Data, size_t Length);

private:
    void ReceiveLoop();
    bool SendRaw(const uint8_t* Data, size_t Length);
    void DrainDatagrams(HostSocket Handle, uint8_t* Buffer, size_t Capacity);
    bool IsFromRouter(const sockaddr_in& Src) const;
    void HandleRouterPacket(const DecodedRouterPacket& Packet);
    void HandleRouterAck();
    void HandleRelayPeer(const DecodedRouterPacket& Packet);
    void SendRegistrationOrPing(std::chrono::steady_clock::time_point& LastSent);

    uint32_t LocalPid{0};
    uint32_t ServerAddress{0};
    uint16_t RouterPort{0};
    PacketCallback OnPacket;

    HostSocket Socket{InvalidHostSocket};
    std::mutex SendMutex;
    std::mutex StateMutex;
    std::condition_variable AckCv;
    std::atomic<bool> StopRequested{false};
    std::atomic<bool> Registered{false};
    const std::chrono::milliseconds PingInterval;
    // Written only by the receive thread (and by Start before it spawns).
    std::chrono::steady_clock::time_point LastReply{};
    std::thread Worker;
};

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Net
