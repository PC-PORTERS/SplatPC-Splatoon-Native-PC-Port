#pragma once

#include <cstdint>
#include <filesystem>
#include <istream>
#include <optional>
#include <string>

namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer {

// Local account: a random principal id and a password generated once, never shown to the player.
struct Identity {
    uint32_t Pid{0};
    std::string Password;
};

inline constexpr uint32_t IdentityPidBase = 0x10000000u;
inline constexpr uint32_t IdentityPidSpan = 0x6FFFFFFFu;

bool IsValidIdentity(const Identity& Id);
std::optional<Identity> ParseIdentity(std::istream& In);

// Throws std::runtime_error when the file is corrupt or cannot be written: a broken identity must be visible.
Identity LoadOrCreateIdentity(const std::filesystem::path& File);

// "5eea2491" (file names, NEX tokens) and "0x5eea2491" (JSON bodies of the social routes).
std::string FormatPid(uint32_t Pid);
std::string FormatPidPrefixed(uint32_t Pid);

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer
