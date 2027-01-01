#include "Online/Backends/SplatPcServer/Identity.hpp"
#include "Online/Backends/SplatPcServer/LoginFlow.hpp"
#include "Online/Backends/SplatPcServer/Net/PrudpAuthClient.hpp"
#include "Online/Backends/SplatPcServer/Net/PrudpCrypto.hpp"
#include "Online/Backends/SplatPcServer/ServerConfig.hpp"
#include "Online/OnlineBackendRegistry.hpp"
#include "Online/OnlineManager.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace SplatPortEngine::Tests {

namespace SplatPcTestsDetail {

namespace Server = Runtime::Online::Backends::SplatPcServer;
namespace Net = Server::Net;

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

class MockAuthTransport final : public Server::AuthTransport {
public:
    bool VersionOk{true};
    std::string VersionDetail{"0.2.0"};
    uint32_t SignupRmc{Net::RmcResultOk};
    std::string SignupUuid{"11111111-2222-3333-4444-555555555555"};
    std::string SignupToken{"tok_udp_1234"};
    uint32_t AccountRmc{Net::RmcResultOk};
    uint32_t AccountRmcAfterSignup{Net::RmcResultOk};
    bool SignupHappenedSinceCheck{false};
    int CheckVersionCalls{0};
    int SignupCalls{0};
    int CheckAccountCalls{0};
    std::string LastTag;
    std::string LastSignupPseudo;
    std::string LastCheckPseudo;

    bool CheckVersion(const std::string& Tag, bool& OutOk, std::string& OutDetail, std::string&) override {
        ++CheckVersionCalls;
        LastTag = Tag;
        OutOk = VersionOk;
        OutDetail = VersionDetail;
        return true;
    }

    bool Signup(uint32_t, const std::string&, const std::string& Pseudo, std::string& OutUuid, std::string& OutToken,
                uint32_t& OutRmcError, std::string&) override {
        ++SignupCalls;
        LastSignupPseudo = Pseudo;
        SignupHappenedSinceCheck = true;
        OutRmcError = SignupRmc;
        OutUuid = SignupUuid;
        OutToken = SignupToken;
        return true;
    }

    bool CheckAccount(uint32_t, const std::string& Pseudo, uint32_t& OutRmcError, std::string&) override {
        ++CheckAccountCalls;
        LastCheckPseudo = Pseudo;
        OutRmcError = SignupHappenedSinceCheck ? AccountRmcAfterSignup : AccountRmc;
        SignupHappenedSinceCheck = false;
        return true;
    }
};

} // namespace SplatPcTestsDetail

TEST_CASE("SplatPcServer PrudpCrypto matches standard MD5, HMAC-MD5, and RC4 vectors", "[online][splatpc-server]") {
    using namespace SplatPcTestsDetail::Net;

    const char* Msg = "abc";
    const auto Digest = Md5Digest({reinterpret_cast<const uint8_t*>(Msg), 3u});
    REQUIRE(Utils::ToHex(Digest) == "900150983cd24fb0d6963f7d28e17f72");

    const char* Key = "Jefe";
    const char* HmacMsg = "what do ya want for nothing?";
    const auto Mac = HmacMd5({reinterpret_cast<const uint8_t*>(Key), 4u},
                             {reinterpret_cast<const uint8_t*>(HmacMsg), std::strlen(HmacMsg)});
    REQUIRE(Utils::ToHex(Mac) == "750c783e6ab0b503eaa86e310a5db738");

    const char* Rc4Key = "Key";
    std::vector<uint8_t> Data{'P', 'l', 'a', 'i', 'n', 't', 'e', 'x', 't'};
    Rc4Cipher Enc({reinterpret_cast<const uint8_t*>(Rc4Key), 3u});
    Enc.Transform(Data);
    REQUIRE(Utils::ToHex(Data) == "bbf316e8d940af0ad3");
    Rc4Cipher Dec({reinterpret_cast<const uint8_t*>(Rc4Key), 3u});
    Dec.Transform(Data);
    REQUIRE(std::string(Data.begin(), Data.end()) == "Plaintext");
}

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

TEST_CASE("SplatPcServer ServerConfig validates and saves Pseudo and Server", "[online][splatpc-server]") {
    SplatPcTestsDetail::ScopedTempDir Dir("splatpc_config_test");
    const auto SettingsPath = Dir.Root / "settings.ini";

    const auto Defaults = SplatPcTestsDetail::Server::LoadServerConfig(SettingsPath);
    REQUIRE(Defaults.Server == SplatPcTestsDetail::Server::ServerDefaults::Server);
    REQUIRE_FALSE(SplatPcTestsDetail::Server::ValidateConfig(Defaults).empty());

    SplatPcTestsDetail::Server::ServerConfig Custom{"Squid", "127.0.0.1:60000"};
    REQUIRE(SplatPcTestsDetail::Server::ValidateConfig(Custom).empty());
    REQUIRE(SplatPcTestsDetail::Server::SaveServerConfig(Custom, SettingsPath));

    const auto Reloaded = SplatPcTestsDetail::Server::LoadServerConfig(SettingsPath);
    REQUIRE(Reloaded.Pseudo == "Squid");
    REQUIRE(Reloaded.Server == "127.0.0.1:60000");

    Custom.Server = "not_an_ip:60000";
    REQUIRE_FALSE(SplatPcTestsDetail::Server::ValidateConfig(Custom).empty());

    Custom.Server = "127.0.0.1:60000";
    Custom.Pseudo = "a ";
    REQUIRE_FALSE(SplatPcTestsDetail::Server::ValidateConfig(Custom).empty());
    Custom.Pseudo = "Player";
    const auto ReservedProblems = SplatPcTestsDetail::Server::ValidateConfig(Custom);
    REQUIRE(ReservedProblems.size() == 1);
    REQUIRE(ReservedProblems.front().find("reserved") != std::string::npos);
}

TEST_CASE("SplatPcServer LoginFlow checks version, registers once, and recovers from DB wipe or detects bans",
          "[online][splatpc-server]") {
    SplatPcTestsDetail::ScopedTempDir Dir("splatpc_login_test");
    SplatPcTestsDetail::Server::ServerConfig Cfg{"Inkling", "203.0.113.10:60000"};
    SplatPcTestsDetail::Server::Identity Id{0x5EEA2491u, "abcdefghijklmnop"};

    SplatPcTestsDetail::MockAuthTransport Auth;
    Auth.VersionOk = false;
    Auth.VersionDetail = "outdated 0.0.0, latest is 0.2.0";
    const auto Outdated = SplatPcTestsDetail::Server::SignIn(Auth, Cfg, Id, Dir.Root);
    REQUIRE_FALSE(Outdated.Ok);
    REQUIRE(Outdated.Error == "outdated 0.0.0, latest is 0.2.0");
    REQUIRE(Auth.SignupCalls == 0);

    Auth.VersionOk = true;
    Auth.VersionDetail = "0.2.0";
    const auto First = SplatPcTestsDetail::Server::SignIn(Auth, Cfg, Id, Dir.Root);
    REQUIRE(First.Ok);
    REQUIRE(First.Uuid == Auth.SignupUuid);
    REQUIRE(First.Token == Auth.SignupToken);
    REQUIRE(Auth.SignupCalls == 1);
    REQUIRE(Auth.CheckAccountCalls == 0);

    // Second sign-in against the same server verifies existing account without re-registering.
    Auth.SignupHappenedSinceCheck = false;
    const auto Second = SplatPcTestsDetail::Server::SignIn(Auth, Cfg, Id, Dir.Root);
    REQUIRE(Second.Ok);
    REQUIRE(Auth.SignupCalls == 1);
    REQUIRE(Auth.CheckAccountCalls == 1);

    // If the server DB was reset, Login returns BadUser so client re-registers via Signup.
    Auth.AccountRmc = SplatPcTestsDetail::Net::RmcErrorBadUser;
    Auth.AccountRmcAfterSignup = SplatPcTestsDetail::Net::RmcResultOk;
    const auto Recovered = SplatPcTestsDetail::Server::SignIn(Auth, Cfg, Id, Dir.Root);
    REQUIRE(Recovered.Ok);
    REQUIRE(Auth.SignupCalls == 2);

    // If Login still returns BadUser after Signup, the account is banned.
    Auth.AccountRmc = SplatPcTestsDetail::Net::RmcErrorBadUser;
    Auth.AccountRmcAfterSignup = SplatPcTestsDetail::Net::RmcErrorBadUser;
    const auto Banned = SplatPcTestsDetail::Server::SignIn(Auth, Cfg, Id, Dir.Root);
    REQUIRE_FALSE(Banned.Ok);
    REQUIRE(Banned.Error == "This account is banned from the server.");

    // Returning account with a taken or invalid pseudo is refused without re-signing up.
    const int SignupsBefore = Auth.SignupCalls;
    Auth.AccountRmc = SplatPcTestsDetail::Net::RmcErrorPseudoTaken;
    const auto LoginTaken = SplatPcTestsDetail::Server::SignIn(Auth, Cfg, Id, Dir.Root);
    REQUIRE_FALSE(LoginTaken.Ok);
    REQUIRE(LoginTaken.Error.find("already taken") != std::string::npos);
    REQUIRE(Auth.LastCheckPseudo == "Inkling");
    REQUIRE(Auth.SignupCalls == SignupsBefore);

    Auth.AccountRmc = SplatPcTestsDetail::Net::RmcErrorPseudoInvalid;
    const auto LoginInvalid = SplatPcTestsDetail::Server::SignIn(Auth, Cfg, Id, Dir.Root);
    REQUIRE_FALSE(LoginInvalid.Ok);
    REQUIRE(LoginInvalid.Error.find("invalid or reserved") != std::string::npos);
    REQUIRE(Auth.SignupCalls == SignupsBefore);

    // Fresh registration with a taken or invalid pseudo is refused and leaves no marker file.
    std::filesystem::remove(Dir.Root / "online_registered.txt");
    Auth.SignupRmc = SplatPcTestsDetail::Net::RmcErrorPseudoTaken;
    const auto SignupTaken = SplatPcTestsDetail::Server::SignIn(Auth, Cfg, Id, Dir.Root);
    REQUIRE_FALSE(SignupTaken.Ok);
    REQUIRE(SignupTaken.Error.find("already taken") != std::string::npos);
    REQUIRE(Auth.LastSignupPseudo == "Inkling");
    REQUIRE_FALSE(std::filesystem::exists(Dir.Root / "online_registered.txt"));

    Auth.SignupRmc = SplatPcTestsDetail::Net::RmcErrorPseudoInvalid;
    const auto SignupInvalid = SplatPcTestsDetail::Server::SignIn(Auth, Cfg, Id, Dir.Root);
    REQUIRE_FALSE(SignupInvalid.Ok);
    REQUIRE(SignupInvalid.Error.find("invalid or reserved") != std::string::npos);
}

} // namespace SplatPortEngine::Tests
