#include "Online/Backends/SplatPcServer/LoginFlow.hpp"
#include "Online/Backends/SplatPcServer/Net/PrudpAuthClient.hpp"
#include "Online/OnlineSettings.hpp"
#include "Utils.hpp"

#include <chrono>
#include <fstream>

namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer {

namespace LoginDetail {

constexpr uint32_t MethodLogin = 1u;
constexpr uint32_t MethodSignup = 10u;
constexpr uint32_t MethodVersionCheck = 1u;

struct RegistrationMarker {
    std::string Server;
    std::string Uuid;
    std::string Token;
};

RegistrationMarker ReadMarker(const std::filesystem::path& Path) {
    RegistrationMarker Out;
    std::ifstream In(Path, std::ios::binary);
    if (!In) return Out;

    for (const auto& [Key, Value] : ParseSettingsStream(In)) {
        if (Key == "server")
            Out.Server = Value;
        else if (Key == "uuid")
            Out.Uuid = Value;
        else if (Key == "token")
            Out.Token = Value;
    }
    return Out;
}

void WriteMarker(const std::filesystem::path& Path, const std::string& Server, const std::string& Uuid,
                 const std::string& Token) {
    std::string Err;
    const std::string Body = "server=" + Utils::Trim(Server) + "\nuuid=" + Uuid + "\ntoken=" + Token + "\n";
    if (!Utils::WriteTextFile(Path.string(), Body, &Err)) {
        Utils::TraceLog(Utils::LogLevel::Warning, "online", "cannot remember the sign-up: %s", Err.c_str());
    }
}

class PrudpAuthTransport final : public AuthTransport {
public:
    PrudpAuthTransport(uint32_t AddrHost, uint16_t PortHost, int TimeoutMs)
        : ServerAddr(AddrHost), ServerPort(PortHost), Timeout(std::chrono::milliseconds(TimeoutMs)) {}

    bool CheckVersion(const std::string& Tag, bool& OutOk, std::string& OutDetail, std::string& OutError) override {
        OutOk = false;
        OutDetail.clear();
        if (!EnsureConnected(OutError)) return false;

        Net::NexStreamWriter Params;
        Params.WriteText(Tag);
        uint32_t Code = 0;
        std::vector<uint8_t> Body;
        if (!Client.Call(Net::NexProtoVersion, MethodVersionCheck, Params.Bytes(), Code, Body, Timeout, OutError)) {
            return false;
        }
        if (Code != Net::RmcResultOk) {
            OutError = "Server refused version check.";
            return false;
        }

        Net::NexStreamReader Reader(Body);
        OutOk = Reader.ReadBool();
        OutDetail = Reader.ReadText();
        if (!Reader.Ok()) {
            OutError = "Malformed version check response.";
            return false;
        }
        return true;
    }

    bool Signup(uint32_t Pid, const std::string& Password, const std::string& Pseudo, std::string& OutUuid,
                std::string& OutToken, uint32_t& OutRmcError, std::string& OutError) override {
        OutUuid.clear();
        OutToken.clear();
        OutRmcError = 0u;
        if (!EnsureConnected(OutError)) return false;

        Net::NexStreamWriter Params;
        Params.WriteU32(Pid);
        Params.WriteText(Password);
        Params.WriteText(Pseudo);
        std::vector<uint8_t> Body;
        if (!Client.Call(Net::NexProtoAuth, MethodSignup, Params.Bytes(), OutRmcError, Body, Timeout, OutError)) {
            return false;
        }
        if (OutRmcError != Net::RmcResultOk) return true;

        Net::NexStreamReader Reader(Body);
        OutUuid = Reader.ReadText();
        OutToken = Reader.ReadText();
        if (!Reader.Ok() || OutUuid.empty() || OutToken.empty()) {
            OutError = "Server returned an invalid sign-up response.";
            return false;
        }
        return true;
    }

    bool CheckAccount(uint32_t Pid, const std::string& Pseudo, uint32_t& OutRmcError, std::string& OutError) override {
        OutRmcError = 0u;
        if (!EnsureConnected(OutError)) return false;

        Net::NexStreamWriter Params;
        Params.WriteText(std::to_string(Pid));
        Params.WriteText(Pseudo);
        std::vector<uint8_t> Body;
        return Client.Call(Net::NexProtoAuth, MethodLogin, Params.Bytes(), OutRmcError, Body, Timeout, OutError);
    }

private:
    bool EnsureConnected(std::string& OutError) {
        if (Client.IsConnected()) return true;
        return Client.Connect(ServerAddr, ServerPort, Timeout, OutError);
    }

    uint32_t ServerAddr{0};
    uint16_t ServerPort{0};
    std::chrono::milliseconds Timeout{6000};
    Net::PrudpAuthClient Client;
};

std::string PseudoErrorMessage(uint32_t RmcErr) {
    if (RmcErr == Net::RmcErrorPseudoTaken) return "This pseudo is already taken. Choose another one.";
    if (RmcErr == Net::RmcErrorPseudoInvalid) return "This pseudo is invalid or reserved. Choose another one.";
    return {};
}

bool RegisterAccount(AuthTransport& Transport, const ServerConfig& Config, const Identity& Id,
                     const std::filesystem::path& MarkerPath, SignInResult& Result) {
    uint32_t RmcErr = 0u;
    if (!Transport.Signup(Id.Pid, Id.Password, Config.Pseudo, Result.Uuid, Result.Token, RmcErr, Result.Error))
        return false;
    if (RmcErr != Net::RmcResultOk) {
        const std::string PseudoErr = PseudoErrorMessage(RmcErr);
        Result.Error = !PseudoErr.empty() ? PseudoErr : "Sign-up refused by the server.";
        return false;
    }
    WriteMarker(MarkerPath, Config.Server, Result.Uuid, Result.Token);
    return true;
}

} // namespace LoginDetail

std::unique_ptr<AuthTransport> MakePrudpAuthTransport(uint32_t ServerAddrHost, uint16_t ServerPortHost, int TimeoutMs) {
    return std::make_unique<LoginDetail::PrudpAuthTransport>(ServerAddrHost, ServerPortHost, TimeoutMs);
}

std::string ClientVersion() {
#ifdef SPLATPORT_APP_VERSION
    return SPLATPORT_APP_VERSION;
#else
    return {};
#endif
}

std::string EffectiveVersionTag() {
    const std::string Version = Utils::Trim(ClientVersion());
    return Version.empty() ? std::string("0.0.0") : Version;
}

SignInResult SignIn(AuthTransport& Transport, const ServerConfig& Config, const Identity& Id,
                    const std::filesystem::path& GameDir) {
    SignInResult Result;

    bool VersionOk = false;
    std::string Detail;
    if (!Transport.CheckVersion(EffectiveVersionTag(), VersionOk, Detail, Result.Error)) return Result;
    if (!VersionOk) {
        Result.Error = Detail.empty() ? "Game version refused by the server." : Detail;
        return Result;
    }

    const auto MarkerPath = GameDir / "online_registered.txt";
    const auto Marker = LoginDetail::ReadMarker(MarkerPath);
    if (!Marker.Server.empty() && Marker.Server == Utils::Trim(Config.Server)) {
        uint32_t AccountCode = 0u;
        if (!Transport.CheckAccount(Id.Pid, Config.Pseudo, AccountCode, Result.Error)) return Result;
        if (AccountCode == Net::RmcResultOk) {
            Result.Uuid = Marker.Uuid;
            Result.Token = Marker.Token;
            Result.Ok = true;
            return Result;
        }
        if (const std::string PseudoErr = LoginDetail::PseudoErrorMessage(AccountCode); !PseudoErr.empty()) {
            Result.Error = PseudoErr;
            return Result;
        }
        // Account missing from DB (e.g. server reset) or banned: attempt sign-up, then verify.
        if (!LoginDetail::RegisterAccount(Transport, Config, Id, MarkerPath, Result)) return Result;
        uint32_t RecheckCode = 0u;
        if (!Transport.CheckAccount(Id.Pid, Config.Pseudo, RecheckCode, Result.Error)) return Result;
        if (RecheckCode == Net::RmcErrorBadUser) {
            Result.Error = "This account is banned from the server.";
            return Result;
        }
        if (const std::string PseudoErr = LoginDetail::PseudoErrorMessage(RecheckCode); !PseudoErr.empty()) {
            Result.Error = PseudoErr;
            return Result;
        }
        if (RecheckCode != Net::RmcResultOk) {
            Result.Error = "Account check refused by the server.";
            return Result;
        }
        Result.Ok = true;
        return Result;
    }

    if (!LoginDetail::RegisterAccount(Transport, Config, Id, MarkerPath, Result)) return Result;
    Result.Ok = true;
    return Result;
}

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer
