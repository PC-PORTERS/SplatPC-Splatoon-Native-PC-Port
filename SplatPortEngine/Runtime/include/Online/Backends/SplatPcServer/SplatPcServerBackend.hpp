#pragma once

#include "Online/Backends/OnlineBackend.hpp"
#include "Online/Backends/SplatPcServer/Identity.hpp"
#include "Online/Backends/SplatPcServer/Net/RouterClient.hpp"
#include "Online/Backends/SplatPcServer/Net/SocketLayer.hpp"
#include "Online/Backends/SplatPcServer/ServerConfig.hpp"
#include "Online/Backends/SplatPcServer/FriendsClient.hpp"
#include "Online/Backends/SplatPcServer/ServerSession.hpp"

#include <atomic>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer {

// Plays on a SplatPC community server
class SplatPcServerBackend final : public OnlineBackend {
public:
    static BackendDescriptor Descriptor();

    SplatPcServerBackend();
    ~SplatPcServerBackend() override;

    BackendDescriptor Describe() const override;
    bool IsOnline() const override { return Online.load(std::memory_order_acquire); }

    void Boot(const std::filesystem::path& SettingsDir) override;
    void Shutdown() override;

    uint32_t GetPrincipalId() const override;
    std::string GetAccountId() const override;
    std::string GetMiiNameUtf8() const override;
    bool AcquireNexToken(uint32_t GameServerId, NexAuthToken& OutToken, std::string& OutError) override;

    bool SupportsBoss() const override { return true; }
    std::filesystem::path GetBossDirectory() const override { return BossDir; }

    bool SupportsFriends() const override { return true; }
    std::filesystem::path GetFriendsDirectory() const override { return FriendsDir; }

    void LoadConfig(const std::filesystem::path& SettingsPath) override;
    bool SaveConfig(const std::filesystem::path& SettingsPath) override;
    bool NeedsStartupPrompt() const override;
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
    uint16_t VirtualLocalPort() const override;

private:
    void ReadInputs();
    void WriteInputs();
    void RefreshProblems();
    Net::NetPolicy::Options BuildPolicyOptions() const;
    void DrawStatus(const SplatModUi* Ui) const;

    // Edited in the startup popup, applied on the next launch.
    ServerConfig Config;
    std::vector<std::string> Problems;
    std::filesystem::path LoadedSettingsPath;
    std::string StatusMessage;

    char PseudoInput[16]{};
    char ServerInput[48]{};

    // Fixed at Boot: what the running game actually uses.
    std::atomic<bool> Online{false};
    std::string BootError;
    ServerConfig ActiveConfig;
    ServerAddress Address;
    Identity LocalIdentity;
    std::filesystem::path GameDir;
    std::filesystem::path BossDir;

    std::unique_ptr<Net::SocketLayer> Sockets;
    Net::RouterClient Router;
    std::filesystem::path FriendsDir;
    FriendsClient Friends;
    ServerSession Session;
};

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer
