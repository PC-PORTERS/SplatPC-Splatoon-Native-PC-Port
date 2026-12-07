#include "Online/OnlineLogin.hpp"
#include "Utils.hpp"

#include <charconv>
#include <cstdio>
#include <fstream>
#include <regex>

namespace SplatPortEngine::Runtime::Online {
namespace LoginDetail {

static std::string PidHex(uint32_t Pid) {
    char Buf[16];
    std::snprintf(Buf, sizeof(Buf), "0x%08x", Pid);
    return Buf;
}

static void WriteAtomic(const std::filesystem::path& Path, const std::string& Text) {
    std::error_code Ec;
    if (!Path.parent_path().empty()) std::filesystem::create_directories(Path.parent_path(), Ec);
    auto Tmp = Path;
    Tmp += ".tmp";
    {
        std::ofstream Out(Tmp, std::ios::binary | std::ios::trunc);
        Out << Text;
    }
    std::filesystem::rename(Tmp, Path, Ec);
    if (Ec) std::filesystem::remove(Tmp, Ec);
}

static std::string FormatSemver(const std::array<int, 3>& V) {
    return std::to_string(V[0]) + "." + std::to_string(V[1]) + "." + std::to_string(V[2]);
}

static std::string ErrorText(const nlohmann::json& Body, const std::string& Fallback) {
    if (Body.is_object() && Body.contains("error") && Body["error"].is_string()) {
        const std::string S = Body["error"].get<std::string>();
        if (!S.empty()) return S;
    }
    return Fallback;
}

} // namespace LoginDetail

std::optional<std::array<int, 3>> ParseSemver(const std::string& Text) {
    static const std::regex VerRx(R"(^v?(\d+)\.(\d+)(?:\.(\d+))?$)");
    const std::string Cleaned = Utils::Trim(Text);
    std::smatch M;
    if (!std::regex_match(Cleaned, M, VerRx)) return std::nullopt;
    std::array<int, 3> Out{0, 0, 0};
    for (size_t I = 0; I < 3; ++I) {
        if (!M[I + 1].matched) continue;
        const std::string S = M[I + 1].str();
        int Val = 0;
        const auto R = std::from_chars(S.data(), S.data() + S.size(), Val);
        if (R.ec != std::errc{} || R.ptr != S.data() + S.size()) return std::nullopt;
        Out[I] = Val;
    }
    return Out;
}

std::string DeriveHealthPath(const std::string& RegisterPath) {
    static constexpr const char Suffix[] = "/register";
    const size_t N = sizeof(Suffix) - 1;
    if (RegisterPath.size() >= N && RegisterPath.compare(RegisterPath.size() - N, N, Suffix) == 0)
        return RegisterPath.substr(0, RegisterPath.size() - N) + "/health";
    return "/health";
}

bool IsValidPseudo(const std::string& Pseudo) {
    static const std::regex PseudoRx(R"(^[A-Za-z0-9 _.\-]{2,10}$)");
    return std::regex_match(Pseudo, PseudoRx);
}

bool CheckServerVersion(HttpTransport& Transport, const std::string& HealthPath, const std::string& InstalledVersion,
                        std::string& ErrorOut) {
    ErrorOut.clear();
    const HttpReply R = Transport.Request("GET", HealthPath.empty() ? "/health" : HealthPath, nullptr);
    if (R.Status != 200 || !R.Body.is_object()) return true;
    auto Minimum = ParseSemver(R.Body.value("min_client_version", std::string()));
    if (R.Body.value("integrity_mode", std::string()) == "enforce") {
        if (auto Latest = ParseSemver(R.Body.value("latest_version", std::string()))) {
            if (!Minimum || *Latest > *Minimum) Minimum = Latest;
        }
    }
    const auto Installed = ParseSemver(InstalledVersion);
    if (Minimum && Installed && *Installed < *Minimum) {
        ErrorOut = "This server needs version " + LoginDetail::FormatSemver(*Minimum) + " or newer.";
        return false;
    }
    return true;
}

bool EnsureRegistered(HttpTransport& Transport, const std::string& RegisterUrl, const std::string& RegisterPath,
                      const std::filesystem::path& GameDir, uint32_t Pid, const std::string& Password,
                      std::string& ErrorOut) {
    ErrorOut.clear();
    if (RegisterUrl.empty()) return true;
    const auto Marker = GameDir / "online_registered.txt";
    {
        std::ifstream In(Marker, std::ios::binary);
        std::string Line;
        if (In && std::getline(In, Line) && Utils::Trim(Line) == Utils::Trim(RegisterUrl)) return true;
    }
    const nlohmann::json Payload = {{"pid", LoginDetail::PidHex(Pid)}, {"password", Password}};
    const HttpReply R = Transport.Request("POST", RegisterPath.empty() ? "/register" : RegisterPath, &Payload);
    if (R.Status == 0) {
        ErrorOut = "The server cannot be reached.";
        return false;
    }
    if (R.Status >= 400) {
        ErrorOut = R.Status == 409   ? "This account exists with another password."
                   : R.Status == 429 ? "Too many sign-ups. Try again later."
                   : R.Status == 403 ? "This account is banned from the server."
                                     : "Sign-up refused (" + std::to_string(R.Status) + ").";
        return false;
    }
    LoginDetail::WriteAtomic(Marker, Utils::Trim(RegisterUrl) + "\n");
    return true;
}

bool PerformAccountLogin(HttpTransport& Transport, const std::string& RegisterUrl, const std::string& RegisterPath,
                         const std::filesystem::path& GameDir, uint32_t Pid, const std::string& Password,
                         const std::string& Pseudo, const std::string& InstalledVersion,
                         const nlohmann::json& ClientProof, std::string& TokenOut, std::string& ErrorOut,
                         std::string& DetailOut) {
    TokenOut.clear();
    ErrorOut.clear();
    DetailOut.clear();
    if (!IsValidPseudo(Pseudo)) {
        ErrorOut = "Pseudo must be 2 to 10 characters (letters, digits, space, _ - .).";
        return false;
    }
    if (!CheckServerVersion(Transport, DeriveHealthPath(RegisterPath), InstalledVersion, ErrorOut)) return false;
    if (!RegisterUrl.empty() && RegisterPath != "/") {
        if (!EnsureRegistered(Transport, RegisterUrl, RegisterPath, GameDir, Pid, Password, ErrorOut)) return false;
    }
    const auto Pr =
        Transport.Post("pseudo", {{"pid", LoginDetail::PidHex(Pid)}, {"password", Password}, {"pseudo", Pseudo}});
    if (Pr.Status == 0) {
        ErrorOut = "The server cannot be reached.";
        return false;
    }
    if (Pr.Status == 409) {
        ErrorOut = "This pseudo is already taken.";
        return false;
    }
    if (Pr.Status == 403) {
        ErrorOut = "This account is banned.";
        return false;
    }
    if (Pr.Status >= 400) {
        ErrorOut = LoginDetail::ErrorText(Pr.Body, "Pseudo refused.");
        return false;
    }

    const auto Sr =
        Transport.Post("session", {{"pid", LoginDetail::PidHex(Pid)}, {"password", Password}, {"client", ClientProof}});
    if (Sr.Status == 0) {
        ErrorOut = "The server cannot be reached.";
        return false;
    }
    if (Sr.Status == 426) {
        const std::string Text = LoginDetail::ErrorText(Sr.Body, "");
        if (Sr.Body.is_object() && Sr.Body.value("reason", nlohmann::json()) == "revision" && !Text.empty()) {
            ErrorOut = Text;
        } else {
            ErrorOut = "Game files not recognised by the server.";
            DetailOut = Text;
        }
        return false;
    }
    if (Sr.Status == 403) {
        ErrorOut = "This account is banned.";
        return false;
    }
    if (Sr.Status != 200 || !Sr.Body.is_object() || !Sr.Body.value("token", nlohmann::json()).is_string()) {
        ErrorOut = LoginDetail::ErrorText(Sr.Body, "Sign-in refused.");
        return false;
    }
    TokenOut = Sr.Body["token"].get<std::string>();
    if (TokenOut.empty()) {
        ErrorOut = "Server returned an empty session token.";
        return false;
    }
    return true;
}

void WriteLoginState(const std::filesystem::path& FriendsDir, const std::string& Message, const std::string& Detail) {
    if (FriendsDir.empty()) return;
    std::string Lines = "msg|" + Message + "\n";
    if (!Detail.empty()) Lines += "detail|" + Detail + "\n";
    LoginDetail::WriteAtomic(FriendsDir / "state.res", Lines);
}

} // namespace SplatPortEngine::Runtime::Online
