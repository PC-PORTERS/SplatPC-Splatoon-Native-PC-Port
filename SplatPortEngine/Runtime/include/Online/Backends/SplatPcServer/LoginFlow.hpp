#pragma once

#include "Online/Backends/SplatPcServer/Identity.hpp"
#include "Online/Backends/SplatPcServer/ServerConfig.hpp"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>

namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer {

class AuthTransport {
public:
    virtual ~AuthTransport() = default;

    virtual bool CheckVersion(const std::string& Tag, bool& OutOk, std::string& OutDetail, std::string& OutError) = 0;
    virtual bool Signup(uint32_t Pid, const std::string& Password, const std::string& Pseudo, std::string& OutUuid,
                        std::string& OutToken, uint32_t& OutRmcError, std::string& OutError) = 0;
    virtual bool CheckAccount(uint32_t Pid, const std::string& Pseudo, uint32_t& OutRmcError,
                              std::string& OutError) = 0;
};

struct SignInResult {
    bool Ok{false};
    std::string Uuid;
    std::string Token;
    std::string Error;
};

std::unique_ptr<AuthTransport> MakePrudpAuthTransport(uint32_t ServerAddrHost, uint16_t ServerPortHost, int TimeoutMs);

// Version tag embedded at build time ("" when unversioned).
std::string ClientVersion();

// Tag sent to Version.Check ("0.0.0" for unversioned dev builds so MIN_TAG="" passes).
std::string EffectiveVersionTag();

// Checks client version and ensures the PID is registered on the server over UDP PRUDP/RMC.
SignInResult SignIn(AuthTransport& Transport, const ServerConfig& Config, const Identity& Id,
                    const std::filesystem::path& GameDir);

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer
