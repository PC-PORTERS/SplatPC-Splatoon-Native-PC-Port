#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

struct SplatModUi;

namespace SplatPortEngine::Runtime::Online::Backends {

struct BackendDescriptor {
    std::string_view Id;
    std::string_view DisplayName;
    std::string_view Description;
};

struct NexAuthToken {
    std::string Host;
    std::string NexPassword;
    std::string Token;
    uint16_t Port{0};
};

struct SocketEndpoint {
    uint32_t AddressHost{0};
    uint16_t PortHost{0};
};

namespace SocketErr {

inline constexpr uint32_t Ok = 0u;
inline constexpr uint32_t WouldBlock = 6u;
inline constexpr uint32_t Invalid = 11u;
inline constexpr uint32_t Family = 21u;
inline constexpr uint32_t BadFd = 24u;
inline constexpr uint32_t Fault = 29u;
inline constexpr uint32_t Blocked = 41u;
inline constexpr uint32_t Full = 51u;

} // namespace SocketErr

// Self-contained base interface for online/offline backends.
class OnlineBackend {
public:
    virtual ~OnlineBackend() = default;

    OnlineBackend(const OnlineBackend&) = delete;
    OnlineBackend& operator=(const OnlineBackend&) = delete;
    OnlineBackend(OnlineBackend&&) = delete;
    OnlineBackend& operator=(OnlineBackend&&) = delete;

    virtual BackendDescriptor Describe() const = 0;
    virtual bool IsOnline() const = 0;

    virtual void Boot(const std::filesystem::path& SettingsDir) = 0;
    virtual void Shutdown() = 0;

    // Account / NEX / Services.
    virtual uint32_t GetPrincipalId() const = 0;
    virtual std::string GetAccountId() const = 0;
    virtual std::string GetMiiNameUtf8() const = 0;
    virtual bool AcquireNexToken(uint32_t GameServerId, NexAuthToken& OutToken, std::string& OutError) = 0;

    virtual bool SupportsFriends() const { return false; }
    virtual std::filesystem::path GetFriendsDirectory() const { return {}; }
    virtual bool SupportsBoss() const { return false; }
    virtual std::filesystem::path GetBossDirectory() const { return {}; }
    virtual std::string PreferredConsoleLanguage() const { return {}; }

    // Per-backend configuration and UI.
    virtual void LoadConfig(const std::filesystem::path& SettingsPath) = 0;
    virtual bool SaveConfig(const std::filesystem::path& SettingsPath) = 0;
    virtual bool NeedsStartupPrompt() const { return false; }
    // StartupMode=true allows editing launch-only settings (e.g. username); false renders them read-only.
    virtual int DrawConfigUi(const SplatModUi* Ui, bool StartupMode) = 0;

    // Complete packet/socket & network handling owned by the backend.
    virtual int Socket(int Domain, int Type, int Protocol, uint32_t& OutGuestErr) = 0;
    virtual int Close(uint32_t Fd, uint32_t& OutGuestErr) = 0;
    virtual int Bind(uint32_t Fd, const SocketEndpoint& Local, uint32_t& OutGuestErr) = 0;
    virtual int Connect(uint32_t Fd, const SocketEndpoint& Remote, uint32_t& OutGuestErr) = 0;
    virtual int ShutdownSocket(uint32_t Fd, int How, uint32_t& OutGuestErr) = 0;
    virtual int GetSockName(uint32_t Fd, SocketEndpoint& OutLocal, uint32_t& OutGuestErr) = 0;
    virtual int SetSockOpt(uint32_t Fd, int GuestLevel, uint32_t GuestOpt, uint32_t Word0, uint32_t Word1,
                           uint32_t ValLen, uint32_t& OutGuestErr) = 0;
    virtual int Select(int Nfds, uint32_t& ReadBits, uint32_t& WriteBits, uint32_t& ExceptBits, int64_t TimeoutUs,
                       uint32_t& OutGuestErr) = 0;

    virtual int Send(uint32_t Fd, const uint8_t* Data, size_t Length, uint32_t Flags, uint32_t& OutGuestErr) = 0;
    virtual int Recv(uint32_t Fd, uint8_t* Data, size_t Capacity, uint32_t Flags, uint32_t& OutGuestErr) = 0;
    virtual int SendTo(uint32_t Fd, const uint8_t* Data, size_t Length, uint32_t Flags, const SocketEndpoint& Dest,
                       uint32_t& OutGuestErr) = 0;
    virtual int RecvFrom(uint32_t Fd, uint8_t* Data, size_t Capacity, uint32_t Flags, SocketEndpoint* OutSrc,
                         uint32_t& OutGuestErr) = 0;

    virtual bool AllowPeer(uint32_t AddressHost) = 0;
    virtual std::optional<uint32_t> ResolveHost(const std::string& Name) const = 0;
    virtual uint32_t AssignedAddress() const = 0;
    virtual uint32_t AssignedSubnet() const = 0;
    virtual uint16_t VirtualLocalPort() const { return 0u; }

protected:
    OnlineBackend() = default;
};

} // namespace SplatPortEngine::Runtime::Online::Backends
