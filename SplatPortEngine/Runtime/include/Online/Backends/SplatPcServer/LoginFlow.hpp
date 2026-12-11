#pragma once

#include "Online/Backends/SplatPcServer/HttpTransport.hpp"
#include "Online/Backends/SplatPcServer/Identity.hpp"
#include "Online/Backends/SplatPcServer/ServerConfig.hpp"

#include <array>
#include <filesystem>
#include <optional>
#include <string>

namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer {

struct HealthResult {
    bool Ok{false};
    uint16_t RouterPort{0};
    std::string Error;
};

struct SignInResult {
    bool Ok{false};
    uint16_t RouterPort{0};
    std::string Token;
    std::string Error;
};

std::optional<std::array<int, 3>> ParseSemver(const std::string& Text);
std::string DeriveHealthPath(const std::string& RegisterPath);

// Version the server gets to compare with its minimum; "" when the build carries no release version.
std::string ClientVersion();

// {"version", "signature"}: the signature is a per-release key checked by servers that enforce versions.
nlohmann::json BuildClientProof();

HealthResult CheckServerHealth(HttpTransport& Transport, const std::string& HealthPath,
                               const std::string& InstalledVersion);

// Creates the account on the server once per register address (a marker file remembers it).
bool EnsureRegistered(HttpTransport& Transport, const std::string& RegisterUrl, const std::string& RegisterPath,
                      const std::string& RegisterToken, const std::filesystem::path& GameDir, const Identity& Id,
                      std::string& ErrorOut);

// Version check, sign-up, pseudo claim and session token, in that order.
SignInResult SignIn(HttpTransport& Transport, const ServerConfig& Config, const Identity& Id,
                    const std::filesystem::path& GameDir);

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer
