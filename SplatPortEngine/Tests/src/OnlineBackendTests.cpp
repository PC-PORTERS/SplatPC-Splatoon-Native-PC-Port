#include "Cafe/NnAct.hpp"
#include "GameRevision.hpp"
#include "Online/Backends/Offline/OfflineBackend.hpp"
#include "Online/OnlineBackendRegistry.hpp"
#include "Online/OnlineManager.hpp"
#include "Online/OnlineSettings.hpp"
#include "SplatModApi.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstdio>
#include <filesystem>
#include <string>

namespace SplatPortEngine::Tests {

namespace OfflineBackendTestsDetail {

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

} // namespace OfflineBackendTestsDetail

TEST_CASE("OnlineBackendRegistry registers built-in backends and prevents duplicates", "[online][registry]") {
    OfflineBackendTestsDetail::ScopedOnlineReset Guard("splatport_online_registry_test");
    auto& Registry = Runtime::Online::OnlineBackendRegistry::Instance();

    Registry.EnsureBuiltInsRegistered();
    const auto List = Registry.List();
    REQUIRE(List.size() >= 1u);
    REQUIRE(List[0].Id == "offline");
    REQUIRE(List[0].DisplayName == "Offline");
#if SPLATPORT_GAME_REVISION == 288
    REQUIRE(List.size() == 2u);
    REQUIRE(List[1].Id == "splatpc-server");
    REQUIRE(List[1].DisplayName == "SplatPC Server");
#else
    REQUIRE(List.size() == 1u);
    REQUIRE_FALSE(Registry.Contains("splatpc-server"));
#endif

    REQUIRE_FALSE(Registry.Register(
        {"", "Bad", "Empty"}, []() -> std::unique_ptr<Runtime::Online::Backends::OnlineBackend> { return nullptr; }));
    REQUIRE_FALSE(Registry.Register<Runtime::Online::Backends::Offline::OfflineBackend>());
    REQUIRE_FALSE(
        Registry.Register({"offline", "Dup", "Dup"}, []() -> std::unique_ptr<Runtime::Online::Backends::OnlineBackend> {
            return std::make_unique<Runtime::Online::Backends::Offline::OfflineBackend>();
        }));
}

TEST_CASE("OfflineBackend disables online services, disables sockets, and persists launch prompt + name",
          "[online][offline]") {
    OfflineBackendTestsDetail::ScopedOnlineReset Guard("splatport_offline_backend_test");

    Runtime::Online::OnlineManager::Boot(Guard.SettingsPath);
    REQUIRE_FALSE(Runtime::Online::OnlineManager::IsOnline());
    REQUIRE(Runtime::Online::OnlineManager::ActiveBackendId() == "offline");
    REQUIRE(Runtime::Online::OnlineManager::NeedsStartupPrompt());

    auto& Backend = Runtime::Online::OnlineManager::ActiveBackend();
    REQUIRE(Backend.GetPrincipalId() == 0u);
    REQUIRE(Backend.GetAccountId().empty());
    REQUIRE(Backend.AssignedAddress() == 0u);
    REQUIRE(Backend.AssignedSubnet() == 0u);
    REQUIRE_FALSE(Backend.ResolveHost("nncs1.app.nintendowifi.net").has_value());

    Runtime::Online::Backends::NexAuthToken Token;
    std::string Err;
    REQUIRE_FALSE(Backend.AcquireNexToken(0x10176900u, Token, Err));
    REQUIRE_FALSE(Err.empty());

    uint32_t GuestErr = 0u;
    REQUIRE(Backend.Socket(2, 2, 17, GuestErr) < 0);
    REQUIRE(GuestErr == Runtime::Online::Backends::SocketErr::Blocked);
    const uint8_t Payload[4] = {'T', 'E', 'S', 'T'};
    REQUIRE(Backend.SendTo(0u, Payload, sizeof(Payload), 0u, {0x7F000001u, 5000u}, GuestErr) < 0);
    REQUIRE(GuestErr == Runtime::Online::Backends::SocketErr::Blocked);

    REQUIRE(Runtime::Online::OnlineManager::SaveStartupSelection("offline", Backend, false));
    REQUIRE(Runtime::Online::UpdateSettingsFile({{"player_name", "InklingTestName"}}, Guard.SettingsPath));

    Runtime::Online::OnlineManager::Boot(Guard.SettingsPath);
    REQUIRE_FALSE(Runtime::Online::OnlineManager::NeedsStartupPrompt());
    REQUIRE(Runtime::Online::OnlineManager::ActiveBackend().GetMiiNameUtf8() == "InklingTes");
    REQUIRE(Runtime::Cafe::ActActiveMiiName() == u"InklingTes");

    REQUIRE(Runtime::Online::OnlineManager::SetPromptOnLaunch(true));
    Runtime::Online::OnlineManager::Boot(Guard.SettingsPath);
    REQUIRE(Runtime::Online::OnlineManager::PromptOnLaunch());
    REQUIRE(Runtime::Online::OnlineManager::NeedsStartupPrompt());

    SplatModUi FakeUi{};
    FakeUi.text = [](void*, const char*) {};
    FakeUi.text_wrapped = [](void*, const char*) {};
    FakeUi.text_colored = [](void*, float, float, float, float, const char*) {};
    FakeUi.spacing = [](void*) {};
    FakeUi.input_text = [](void*, const char*, const char*, char* Buf, size_t Cap) {
        std::snprintf(Buf, Cap, "SquidKid");
        return true;
    };
    FakeUi.button = [](void*, const char*, float) { return true; };

    // In-game consultation does not mutate launch-only settings like username.
    Runtime::Online::OnlineManager::ActiveBackend().DrawConfigUi(&FakeUi, false);
    REQUIRE(Runtime::Online::OnlineManager::ActiveBackend().GetMiiNameUtf8() == "InklingTes");

    // Startup modal allows editing and saving launch-only settings.
    auto& EditableBackend = Runtime::Online::OnlineManager::ActiveBackend();
    EditableBackend.DrawConfigUi(&FakeUi, true);
    REQUIRE(Runtime::Online::OnlineManager::SaveStartupSelection("offline", EditableBackend, false));
    REQUIRE(EditableBackend.GetMiiNameUtf8() == "SquidKid");

    Runtime::Online::OnlineManager::Boot(Guard.SettingsPath);
    REQUIRE(Runtime::Online::OnlineManager::ActiveBackend().GetMiiNameUtf8() == "SquidKid");
}

} // namespace SplatPortEngine::Tests
