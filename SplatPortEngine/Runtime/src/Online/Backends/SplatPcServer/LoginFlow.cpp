#include "Online/Backends/SplatPcServer/LoginFlow.hpp"
#include "Utils.hpp"

#include <charconv>
#include <fstream>
#include <regex>

namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer {

namespace LoginDetail {

std::string FormatSemver(const std::array<int, 3>& Version) {
    return std::to_string(Version[0]) + "." + std::to_string(Version[1]) + "." + std::to_string(Version[2]);
}

std::string ErrorText(const nlohmann::json& Body, const std::string& Fallback) {
    if (Body.is_object() && Body.contains("error") && Body["error"].is_string()) {
        const std::string Text = Body["error"].get<std::string>();
        if (!Text.empty()) return Text;
    }
    return Fallback;
}

std::string FailureText(const HttpReply& Reply, const std::string& Action) {
    if (Reply.Status == 0) return "The server cannot be reached.";
    return ErrorText(Reply.Body, Action + " refused (" + std::to_string(Reply.Status) + ").");
}

} // namespace LoginDetail

std::optional<std::array<int, 3>> ParseSemver(const std::string& Text) {
    static const std::regex VersionRegex(R"(^v?(\d+)\.(\d+)(?:\.(\d+))?$)");

    const std::string Cleaned = Utils::Trim(Text);
    std::smatch Match;
    if (!std::regex_match(Cleaned, Match, VersionRegex)) return std::nullopt;

    std::array<int, 3> Out{0, 0, 0};
    for (size_t I = 0; I < 3; ++I) {
        if (!Match[I + 1].matched) continue;

        const std::string Part = Match[I + 1].str();
        const auto Result = std::from_chars(Part.data(), Part.data() + Part.size(), Out[I]);
        if (Result.ec != std::errc{} || Result.ptr != Part.data() + Part.size()) return std::nullopt;
    }
    return Out;
}

std::string DeriveHealthPath(const std::string& RegisterPath) {
    static constexpr std::string_view Suffix = "/register";

    if (RegisterPath.size() >= Suffix.size() && RegisterPath.ends_with(Suffix))
        return RegisterPath.substr(0, RegisterPath.size() - Suffix.size()) + "/health";
    return "/health";
}

std::string ClientVersion() {
#ifdef SPLATPORT_APP_VERSION
    return SPLATPORT_APP_VERSION;
#else
    return {};
#endif
}

nlohmann::json BuildClientProof() {
    std::string Signature = Utils::GetEnv("SPLATPORT_VERSION_SIGNATURE");
#ifdef SPLATPORT_VERSION_SIGNATURE
    if (Signature.empty()) Signature = SPLATPORT_VERSION_SIGNATURE;
#endif

    nlohmann::json Proof = {{"version", ClientVersion()}};
    if (!Signature.empty()) Proof["signature"] = Signature;
    return Proof;
}

HealthResult CheckServerHealth(HttpTransport& Transport, const std::string& HealthPath,
                               const std::string& InstalledVersion) {
    HealthResult Out;

    const HttpReply Reply = Transport.Request("GET", HealthPath.empty() ? "/health" : HealthPath, nullptr);
    if (Reply.Status == 0) {
        Out.Error = "The server cannot be reached.";
        return Out;
    }
    if (Reply.Status != 200 || !Reply.Body.is_object()) {
        Out.Error = "Server health check failed (" + std::to_string(Reply.Status) + ").";
        return Out;
    }

    auto Minimum = ParseSemver(Reply.Body.value("min_client_version", std::string()));
    if (Reply.Body.value("version_enforced", false)) {
        if (auto Latest = ParseSemver(Reply.Body.value("latest_version", std::string()))) {
            if (!Minimum || *Latest > *Minimum) Minimum = Latest;
        }
    }

    const auto Installed = ParseSemver(InstalledVersion);
    if (Minimum && Installed && *Installed < *Minimum) {
        Out.Error = "This server needs version " + LoginDetail::FormatSemver(*Minimum) + " or newer.";
        return Out;
    }

    const int RouterPort = Reply.Body.value("router_port", 0);
    if (RouterPort <= 0 || RouterPort > 65535) {
        Out.Error = "This server does not expose a UDP router (router_enabled=true is required).";
        return Out;
    }

    Out.Ok = true;
    Out.RouterPort = static_cast<uint16_t>(RouterPort);
    return Out;
}

bool EnsureRegistered(HttpTransport& Transport, const std::string& RegisterUrl, const std::string& RegisterPath,
                      const std::string& RegisterToken, const std::filesystem::path& GameDir, const Identity& Id,
                      std::string& ErrorOut) {
    ErrorOut.clear();

    const auto Marker = GameDir / "online_registered.txt";
    {
        std::ifstream In(Marker, std::ios::binary);
        std::string Line;
        if (In && std::getline(In, Line) && Utils::Trim(Line) == Utils::Trim(RegisterUrl)) return true;
    }

    nlohmann::json Payload = {{"pid", FormatPidPrefixed(Id.Pid)}, {"password", Id.Password}};
    if (!RegisterToken.empty()) Payload["token"] = RegisterToken;
    const HttpReply Reply = Transport.Request("POST", RegisterPath.empty() ? "/register" : RegisterPath, &Payload);
    if (Reply.Status == 0) {
        ErrorOut = "The server cannot be reached.";
        return false;
    }
    if (Reply.Status >= 400) {
        ErrorOut = Reply.Status == 409   ? "This account exists with another password."
                   : Reply.Status == 429 ? "Too many sign-ups. Try again later."
                   : Reply.Status == 403 ? "This account is banned from the server."
                                         : "Sign-up refused (" + std::to_string(Reply.Status) + ").";
        return false;
    }

    std::string WriteError;
    if (!Utils::WriteTextFile(Marker.string(), Utils::Trim(RegisterUrl) + "\n", &WriteError))
        Utils::TraceLog(Utils::LogLevel::Warning, "online", "cannot remember the sign-up: %s", WriteError.c_str());
    return true;
}

SignInResult SignIn(HttpTransport& Transport, const ServerConfig& Config, const Identity& Id,
                    const std::filesystem::path& GameDir) {
    SignInResult Result;

    std::string BaseUrl;
    std::string RegisterPath;
    if (!SplitUrl(Config.RegisterUrl, BaseUrl, RegisterPath)) {
        Result.Error = "Invalid Register URL.";
        return Result;
    }

    const HealthResult Health = CheckServerHealth(Transport, DeriveHealthPath(RegisterPath), ClientVersion());
    if (!Health.Ok) {
        Result.Error = Health.Error;
        return Result;
    }
    Result.RouterPort = Health.RouterPort;

    if (!EnsureRegistered(Transport, Config.RegisterUrl, RegisterPath, Config.RegisterToken, GameDir, Id, Result.Error))
        return Result;

    const std::string Pid = FormatPidPrefixed(Id.Pid);

    const HttpReply Pseudo =
        Transport.Post("pseudo", {{"pid", Pid}, {"password", Id.Password}, {"pseudo", Config.Pseudo}});
    if (Pseudo.Status != 200) {
        Result.Error = Pseudo.Status == 409   ? "This pseudo is already taken."
                       : Pseudo.Status == 403 ? "This account is banned."
                                              : LoginDetail::FailureText(Pseudo, "Pseudo");
        return Result;
    }

    const HttpReply Session =
        Transport.Post("session", {{"pid", Pid}, {"password", Id.Password}, {"client", BuildClientProof()}});
    const bool HasToken = Session.Body.is_object() && Session.Body.value("token", nlohmann::json()).is_string();
    if (Session.Status != 200 || !HasToken) {
        Result.Error = Session.Status == 403 ? "This account is banned." : LoginDetail::FailureText(Session, "Sign-in");
        return Result;
    }

    Result.Token = Session.Body["token"].get<std::string>();
    if (Result.Token.empty()) {
        Result.Error = "Server returned an empty session token.";
        return Result;
    }

    Result.Ok = true;
    return Result;
}

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer
