#pragma once

#include "Online/Backends/OnlineBackend.hpp"

#include <filesystem>
#include <string>

namespace SplatPortEngine::Runtime::Online::Backends::Offline {

// Default backend that disables all online services and network sockets.
class OfflineBackend final : public OnlineBackend {
public:
    static BackendDescriptor Descriptor();

    OfflineBackend();
    ~OfflineBackend() override = default;

    BackendDescriptor Describe() const override;
    bool IsOnline() const override;

    void Boot(const std::filesystem::path& SettingsDir) override;
    void Shutdown() override;

    uint32_t GetPrincipalId() const override;
    std::string GetAccountId() const override;
    std::string GetMiiNameUtf8() const override;
    bool AcquireNexToken(uint32_t GameServerId, NexAuthToken& OutToken, std::string& OutError) override;

    void LoadConfig(const std::filesystem::path& SettingsPath) override;
    bool SaveConfig(const std::filesystem::path& SettingsPath) override;
    int DrawConfigUi(const SplatModUi* Ui, bool StartupMode) override;

    int Socket(int Domain, int Type, int Protocol, uint32_t& OutGuestErr) override;
    int Close(uint32_t Fd, uint32_t& OutGuestErr) override;
    int Bind(uint32_t Fd, const SocketEndpoint& Local, uint32_t& OutGuestErr) override;
    int Connect(uint32_t Fd, const SocketEndpoint& Remote, uint32_t& OutGuestErr) override;
    int ShutdownSocket(uint32_t Fd, int How, uint32_t& OutGuestErr) override;
    int GetSockName(uint32_t Fd, SocketEndpoint& OutLocal, uint32_t& OutGuestErr) override;
    int SetSockOpt(uint32_t Fd, int GuestLevel, uint32_t GuestOpt, uint32_t Word0, uint32_t Word1, uint32_t ValLen,
                   uint32_t& OutGuestErr) override;
    int Select(int Nfds, uint32_t& ReadBits, uint32_t& WriteBits, uint32_t& ExceptBits, int64_t TimeoutUs,
               uint32_t& OutGuestErr) override;

    int Send(uint32_t Fd, const uint8_t* Data, size_t Length, uint32_t Flags, uint32_t& OutGuestErr) override;
    int Recv(uint32_t Fd, uint8_t* Data, size_t Capacity, uint32_t Flags, uint32_t& OutGuestErr) override;
    int SendTo(uint32_t Fd, const uint8_t* Data, size_t Length, uint32_t Flags, const SocketEndpoint& Dest,
               uint32_t& OutGuestErr) override;
    int RecvFrom(uint32_t Fd, uint8_t* Data, size_t Capacity, uint32_t Flags, SocketEndpoint* OutSrc,
                 uint32_t& OutGuestErr) override;

    bool AllowPeer(uint32_t AddressHost) override;
    std::optional<uint32_t> ResolveHost(const std::string& Name) const override;
    uint32_t AssignedAddress() const override;
    uint32_t AssignedSubnet() const override;

private:
    std::string PlayerName{"default"};
    char PlayerNameInput[16]{};
    std::string StatusMessage;
    std::filesystem::path LoadedSettingsPath;
};

} // namespace SplatPortEngine::Runtime::Online::Backends::Offline
