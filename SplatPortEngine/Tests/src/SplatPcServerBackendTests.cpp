#include "Online/Backends/SplatPcServer/Identity.hpp"
#include "Online/Backends/SplatPcServer/LoginFlow.hpp"
#include "Online/Backends/SplatPcServer/ServerConfig.hpp"
#include "Online/Backends/SplatPcServer/SplatPcServerBackend.hpp"
#include "Online/OnlineBackendRegistry.hpp"
#include "Online/OnlineManager.hpp"

#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace SplatPortEngine::Tests {

namespace SplatPcTestsDetail {

namespace Server = Runtime::Online::Backends::SplatPcServer;

struct ScopedTempDir {
    std::filesystem::path Root;

    explicit ScopedTempDir(const char* Name) : Root(std::filesystem::temp_directory_path() / Name) {
        std::error_code Ec;
        std::filesystem::remove_all(Root, Ec);
        std::filesystem::create_directories(Root, Ec);
    }

    ~ScopedTempDir() {
        Runtime::Online::OnlineManager::ResetForTests();
        Runtime::Online::OnlineBackendRegistry::Instance().ClearForTests();
        std::error_code Ec;
        std::filesystem::remove_all(Root, Ec);
    }
};

class MockHttpTransport final : public Server::HttpTransport {
public:
    struct CallRecord {
        std::string Method;
        std::string Path;
        nlohmann::json Body;
    };

    Server::HttpReply HealthReply{
        200, {{"ok", true}, {"min_client_version", "0.1.0"}, {"router_port", 60000}}, 200, {}};
    Server::HttpReply RegisterReply{200, {{"status", "created"}}, 200, {}};
    Server::HttpReply PseudoReply{200, {{"pseudo", "Inkling"}}, 200, {}};
    Server::HttpReply SessionReply{200, {{"token", "tok_test_1234"}}, 200, {}};
    std::vector<CallRecord> Calls;

    Server::HttpReply Post(const std::string& Route, const nlohmann::json& Body) override {
        Calls.push_back({"POST", "/social/" + Route, Body});
        if (Route == "pseudo") return PseudoReply;
        if (Route == "session") return SessionReply;
        return {};
    }

    Server::HttpReply Request(const std::string& Method, const std::string& AbsPath,
                              const nlohmann::json* Body) override {
        Calls.push_back({Method, AbsPath, Body ? *Body : nlohmann::json()});
        if (Method == "GET" && AbsPath == "/health") return HealthReply;
        if (Method == "POST" && AbsPath == "/register") return RegisterReply;
        return {};
    }
};

} // namespace SplatPcTestsDetail

TEST_CASE("SplatPcServer Identity loads, persists, and rejects corrupt files", "[online][splatpc-server]") {
    SplatPcTestsDetail::ScopedTempDir Dir("splatpc_identity_test");
    const auto Path = Dir.Root / "online_identity.ini";

    const auto First = SplatPcTestsDetail::Server::LoadOrCreateIdentity(Path);
    REQUIRE(SplatPcTestsDetail::Server::IsValidIdentity(First));
    REQUIRE(First.Pid >= SplatPcTestsDetail::Server::IdentityPidBase);
    REQUIRE(SplatPcTestsDetail::Server::FormatPidPrefixed(First.Pid) ==
            "0x" + SplatPcTestsDetail::Server::FormatPid(First.Pid));

    const auto Second = SplatPcTestsDetail::Server::LoadOrCreateIdentity(Path);
    REQUIRE(Second.Pid == First.Pid);
    REQUIRE(Second.Password == First.Password);

    std::ofstream Corrupt(Path, std::ios::binary | std::ios::trunc);
    Corrupt << "pid=not_hex\npassword=short\n";
    Corrupt.close();
    REQUIRE_THROWS_AS(SplatPcTestsDetail::Server::LoadOrCreateIdentity(Path), std::runtime_error);
}

TEST_CASE("SplatPcServer ServerConfig validates, saves, and keeps NNCS automatic by default",
          "[online][splatpc-server]") {
    SplatPcTestsDetail::ScopedTempDir Dir("splatpc_config_test");
    const auto SettingsPath = Dir.Root / "settings.ini";

    const auto Defaults = SplatPcTestsDetail::Server::LoadServerConfig(SettingsPath);
    REQUIRE(Defaults.Server == SplatPcTestsDetail::Server::ServerDefaults::Server);
    REQUIRE(Defaults.RegisterUrl == SplatPcTestsDetail::Server::ServerDefaults::RegisterUrl);
    REQUIRE(Defaults.Nncs1.empty());
    REQUIRE(Defaults.Nncs2.empty());
    REQUIRE_FALSE(SplatPcTestsDetail::Server::ValidateConfig(Defaults).empty());

    SplatPcTestsDetail::Server::ServerConfig Custom;
    Custom.Pseudo = "Squid";
    Custom.Server = "127.0.0.1:60000";
    Custom.RegisterUrl = "";
    Custom.RegisterToken = "secret-tok";
    REQUIRE(SplatPcTestsDetail::Server::ValidateConfig(Custom).empty());
    REQUIRE(SplatPcTestsDetail::Server::SaveServerConfig(Custom, SettingsPath));

    const auto Reloaded = SplatPcTestsDetail::Server::LoadServerConfig(SettingsPath);
    REQUIRE(Reloaded.Pseudo == "Squid");
    REQUIRE(Reloaded.Server == "127.0.0.1:60000");
    REQUIRE(Reloaded.RegisterUrl.empty());
    REQUIRE(Reloaded.RegisterToken == "secret-tok");

    const auto AutoNncs = SplatPcTestsDetail::Server::WithResolvedNncs(Custom);
    REQUIRE((AutoNncs.Nncs1.empty() && AutoNncs.Nncs2.empty()));

    Custom.Nncs1 = "127.0.0.1";
    const auto PartialNncs = SplatPcTestsDetail::Server::WithResolvedNncs(Custom);
    REQUIRE(PartialNncs.Nncs2 == "127.0.0.2");

    Custom.RegisterUrl = "ftp://invalid.example";
    REQUIRE_FALSE(SplatPcTestsDetail::Server::ValidateConfig(Custom).empty());
}

TEST_CASE("SplatPcServer LoginFlow requires router_port, checks version, and registers once",
          "[online][splatpc-server]") {
    SplatPcTestsDetail::ScopedTempDir Dir("splatpc_login_test");
    SplatPcTestsDetail::MockHttpTransport Http;
    SplatPcTestsDetail::Server::ServerConfig Cfg{
        "Inkling", "203.0.113.10:60000", "https://srv.example/register", "invite-42", "", ""};
    SplatPcTestsDetail::Server::Identity Id{0x5EEA2491u, "abcdefghijklmnop"};

    REQUIRE(SplatPcTestsDetail::Server::DeriveHealthPath("/sub/register") == "/sub/health");

    const auto MissingRouter =
        SplatPcTestsDetail::Server::CheckServerHealth(Http, "/health", "0.2.0"); // Has router_port=60000 initially.
    REQUIRE((MissingRouter.Ok && MissingRouter.RouterPort == 60000u));

    Http.HealthReply.Body.erase("router_port");
    const auto NoRouter = SplatPcTestsDetail::Server::CheckServerHealth(Http, "/health", "0.2.0");
    REQUIRE_FALSE(NoRouter.Ok);
    REQUIRE(NoRouter.Error.find("router") != std::string::npos);

    Http.HealthReply.Body = {{"ok", true}, {"min_client_version", "0.1.0"}, {"router_port", 60000}};
    REQUIRE_FALSE(SplatPcTestsDetail::Server::CheckServerHealth(Http, "/health", "0.0.9").Ok);

    Http.HealthReply.Body["version_enforced"] = true;
    Http.HealthReply.Body["latest_version"] = "0.3.0";
    REQUIRE_FALSE(SplatPcTestsDetail::Server::CheckServerHealth(Http, "/health", "0.2.0").Ok);

    Http.Calls.clear();
    Http.HealthReply.Body = {{"ok", true}, {"min_client_version", "0.0.0"}, {"router_port", 60000}};
    const auto First = SplatPcTestsDetail::Server::SignIn(Http, Cfg, Id, Dir.Root);
    REQUIRE(First.Ok);
    REQUIRE(First.RouterPort == 60000u);
    REQUIRE(First.Token == "tok_test_1234");
    REQUIRE(Http.Calls.size() == 4u);
    REQUIRE(Http.Calls[1].Path == "/register");
    REQUIRE(Http.Calls[1].Body["token"] == "invite-42");

    Http.Calls.clear();
    const auto Second = SplatPcTestsDetail::Server::SignIn(Http, Cfg, Id, Dir.Root);
    REQUIRE(Second.Ok);
    REQUIRE(Http.Calls.size() == 3u);

    Http.PseudoReply = {409, {{"error", "taken"}}, 409, {}};
    const auto Conflict = SplatPcTestsDetail::Server::SignIn(Http, Cfg, Id, Dir.Root);
    REQUIRE_FALSE(Conflict.Ok);
    REQUIRE(Conflict.Error == "This pseudo is already taken.");
}

} // namespace SplatPortEngine::Tests
