#include "Core/SubSettings/OnlineAccountSubSetting.hpp"
#include "Online/Backends/OnlineBackend.hpp"
#include "Online/OnlineBackendRegistry.hpp"
#include "Online/OnlineManager.hpp"
#include "Online/OnlineSettings.hpp"
#include "SplatModApi.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace SplatPortEngine::Tests {

namespace OnlineManagerTestsDetail {

struct ScopedOnlineReset {
    std::filesystem::path TempDir;
    std::filesystem::path SettingsPath;

    explicit ScopedOnlineReset(const char* Name) {
        TempDir = std::filesystem::temp_directory_path() / Name;
        std::error_code Ec;
        std::filesystem::remove_all(TempDir, Ec);
        std::filesystem::create_directories(TempDir, Ec);
        SettingsPath = TempDir / "settings.ini";
        Runtime::Online::OnlineManager::ResetForTests();
        Runtime::Online::OnlineBackendRegistry::Instance().ClearForTests();
    }

    ~ScopedOnlineReset() {
        Runtime::Online::OnlineManager::ResetForTests();
        Runtime::Online::OnlineBackendRegistry::Instance().ClearForTests();
        std::error_code Ec;
        std::filesystem::remove_all(TempDir, Ec);
    }
};

class MockRoutedBackend final : public Runtime::Online::Backends::OnlineBackend {
public:
    static Runtime::Online::Backends::BackendDescriptor Descriptor() {
        return {"mock_routed", "Mock Routed", "Self-contained test backend with custom packet routing."};
    }
    Runtime::Online::Backends::BackendDescriptor Describe() const override { return Descriptor(); }
    bool IsOnline() const override { return true; }
    void Boot(const std::filesystem::path&) override {}
    void Shutdown() override {}
    uint32_t GetPrincipalId() const override { return 0x12345678u; }
    std::string GetAccountId() const override { return "mk12345678"; }
    std::string GetMiiNameUtf8() const override { return CustomName; }
    bool AcquireNexToken(uint32_t, Runtime::Online::Backends::NexAuthToken& OutToken, std::string&) override {
        OutToken = {"10.0.0.10", "pw", "tok", 60000};
        return true;
    }
    void LoadConfig(const std::filesystem::path& Path) override {
        std::ifstream In(Path, std::ios::binary);
        if (!In) return;
        const auto Map = Runtime::Online::ParseSettingsStream(In);
        if (const auto It = Map.find("mock_name"); It != Map.end() && !It->second.empty()) CustomName = It->second;
    }
    bool SaveConfig(const std::filesystem::path& Path) override {
        return Runtime::Online::UpdateSettingsFile({{"mock_name", CustomName}}, Path);
    }
    int DrawConfigUi(const SplatModUi* Ui, bool) override {
        if (Ui && Ui->text) Ui->text(Ui->user, CustomName.c_str());
        return SPLATMOD_MENU_STAY;
    }

    int Socket(int, int, int, uint32_t& E) override {
        E = 0u;
        return 3;
    }
    int Close(uint32_t, uint32_t& E) override {
        E = 0u;
        return 0;
    }
    int Bind(uint32_t, const Runtime::Online::Backends::SocketEndpoint&, uint32_t& E) override {
        E = 0u;
        return 0;
    }
    int Connect(uint32_t, const Runtime::Online::Backends::SocketEndpoint&, uint32_t& E) override {
        E = 0u;
        return 0;
    }
    int ShutdownSocket(uint32_t, int, uint32_t& E) override {
        E = 0u;
        return 0;
    }
    int GetSockName(uint32_t, Runtime::Online::Backends::SocketEndpoint& L, uint32_t& E) override {
        L = {0x0A000002u, 12345u};
        E = 0u;
        return 0;
    }
    int SetSockOpt(uint32_t, int, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t& E) override {
        E = 0u;
        return 0;
    }
    int Select(int, uint32_t&, uint32_t& W, uint32_t& X, int64_t, uint32_t& E) override {
        W = X = E = 0u;
        return LastSent.empty() ? 0 : 1;
    }
    int Send(uint32_t, const uint8_t* D, size_t L, uint32_t, uint32_t& E) override {
        LastSent.assign(D, D + L);
        E = 0u;
        return static_cast<int>(L);
    }
    int Recv(uint32_t, uint8_t* D, size_t C, uint32_t, uint32_t& E) override {
        const size_t N = std::min(C, LastSent.size());
        if (N) std::memcpy(D, LastSent.data(), N);
        E = 0u;
        return static_cast<int>(N);
    }
    int SendTo(uint32_t, const uint8_t* D, size_t L, uint32_t, const Runtime::Online::Backends::SocketEndpoint& Dest,
               uint32_t& E) override {
        LastDest = Dest;
        LastSent.assign(D, D + L);
        E = 0u;
        return static_cast<int>(L);
    }
    int RecvFrom(uint32_t, uint8_t* D, size_t C, uint32_t, Runtime::Online::Backends::SocketEndpoint* Src,
                 uint32_t& E) override {
        const size_t N = std::min(C, LastSent.size());
        if (N) std::memcpy(D, LastSent.data(), N);
        if (Src) *Src = LastDest;
        E = 0u;
        return static_cast<int>(N);
    }
    bool AllowPeer(uint32_t) override { return true; }
    std::optional<uint32_t> ResolveHost(const std::string& Name) const override {
        return Name == "routed.test" ? std::optional<uint32_t>(0x0A00000Au) : std::nullopt;
    }
    uint32_t AssignedAddress() const override { return 0x0A000002u; }
    uint32_t AssignedSubnet() const override { return 0xFFFFFF00u; }

    Runtime::Online::Backends::SocketEndpoint LastDest{};
    std::vector<uint8_t> LastSent;
    std::string CustomName{"MockPlayer"};
};

} // namespace OnlineManagerTestsDetail

TEST_CASE("OnlineManager supports future self-contained backends and keeps backend fixed during gameplay",
          "[online][manager]") {
    OnlineManagerTestsDetail::ScopedOnlineReset Guard("splatport_routed_backend_test");
    auto& Registry = Runtime::Online::OnlineBackendRegistry::Instance();
    Registry.EnsureBuiltInsRegistered();
    REQUIRE(Registry.Register<OnlineManagerTestsDetail::MockRoutedBackend>());

    REQUIRE(Runtime::Online::UpdateSettingsFile({{"online_backend", "mock_routed"}, {"mock_name", "SquidRouter"}},
                                                Guard.SettingsPath));
    Runtime::Online::OnlineManager::Boot(Guard.SettingsPath);

    REQUIRE(Runtime::Online::OnlineManager::IsOnline());
    REQUIRE(Runtime::Online::OnlineManager::ActiveBackendId() == "mock_routed");
    auto& Active = Runtime::Online::OnlineManager::ActiveBackend();
    REQUIRE(Active.GetPrincipalId() == 0x12345678u);
    REQUIRE(Active.GetMiiNameUtf8() == "SquidRouter");
    REQUIRE(Active.ResolveHost("routed.test") == 0x0A00000Au);

    const uint8_t Packet[3] = {1, 2, 3};
    uint32_t Err = 0u;
    REQUIRE(Active.SendTo(3u, Packet, 3u, 0u, {0x0A00000Au, 9000u}, Err) == 3);
    uint8_t Recv[3]{};
    Runtime::Online::Backends::SocketEndpoint Src{};
    REQUIRE(Active.RecvFrom(3u, Recv, 3u, 0u, &Src, Err) == 3);
    REQUIRE(Src.AddressHost == 0x0A00000Au);
    REQUIRE(Src.PortHost == 9000u);

    // In-game settings tab toggles the launch popup checkbox without changing the running backend.
    bool ToggledPrompt = false;
    SplatModUi FakeUi{};
    FakeUi.text = [](void*, const char*) {};
    FakeUi.text_colored = [](void*, float, float, float, float, const char*) {};
    FakeUi.text_wrapped = [](void*, const char*) {};
    FakeUi.separator = [](void*) {};
    FakeUi.separator_text = [](void*, const char*) {};
    FakeUi.spacing = [](void*) {};
    FakeUi.button = [](void*, const char*, float) { return false; };
    FakeUi.checkbox = [](void*, const char*, bool* Val) {
        *Val = true;
        return true;
    };
    FakeUi.input_text = [](void*, const char*, const char*, char*, size_t) { return false; };

    Runtime::Detail::OnlineAccountSubSetting Tab;
    REQUIRE(Tab.Draw(Renderer::Ui::SubSettingContext{&FakeUi}) == Renderer::Ui::SubSettingAction::Stay);
    ToggledPrompt = Runtime::Online::OnlineManager::PromptOnLaunch();
    REQUIRE(ToggledPrompt);
    REQUIRE(Runtime::Online::OnlineManager::ActiveBackendId() == "mock_routed");
}

} // namespace SplatPortEngine::Tests
