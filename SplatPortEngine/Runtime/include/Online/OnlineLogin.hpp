#pragma once

#include "Online/SocialHttp.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>

namespace SplatPortEngine::Runtime::Online {

std::optional<std::array<int, 3>> ParseSemver(const std::string& Text);
std::string DeriveHealthPath(const std::string& RegisterPath);
bool IsValidPseudo(const std::string& Pseudo);

bool CheckServerVersion(HttpTransport& Transport, const std::string& HealthPath, const std::string& InstalledVersion,
                        std::string& ErrorOut);
bool EnsureRegistered(HttpTransport& Transport, const std::string& RegisterUrl, const std::string& RegisterPath,
                      const std::filesystem::path& GameDir, uint32_t Pid, const std::string& Password,
                      std::string& ErrorOut);
bool PerformAccountLogin(HttpTransport& Transport, const std::string& RegisterUrl, const std::string& RegisterPath,
                         const std::filesystem::path& GameDir, uint32_t Pid, const std::string& Password,
                         const std::string& Pseudo, const std::string& InstalledVersion,
                         const nlohmann::json& ClientProof, std::string& TokenOut, std::string& ErrorOut,
                         std::string& DetailOut);
void WriteLoginState(const std::filesystem::path& FriendsDir, const std::string& Message,
                     const std::string& Detail = "");

} // namespace SplatPortEngine::Runtime::Online
