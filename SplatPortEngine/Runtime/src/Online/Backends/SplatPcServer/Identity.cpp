#include "Online/Backends/SplatPcServer/Identity.hpp"
#include "Online/OnlineSettings.hpp"

#include <charconv>
#include <cstdio>
#include <fstream>
#include <random>
#include <stdexcept>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <bcrypt.h>
#endif

namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer {

namespace IdentityDetail {

uint64_t NextSecureRandom() {
    uint64_t Value = 0;
#if defined(_WIN32)
    if (BCryptGenRandom(nullptr, reinterpret_cast<unsigned char*>(&Value), sizeof(Value), 2) < 0)
        throw std::runtime_error("OS random generator failed");
#else
    std::random_device Device;
    Value = (uint64_t(Device()) << 32) ^ Device();
#endif
    return Value;
}

Identity CreateRandomIdentity() {
    static constexpr char Alphabet[] = "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";

    Identity Id;
    Id.Pid = IdentityPidBase + static_cast<uint32_t>(NextSecureRandom() % IdentityPidSpan);
    for (int I = 0; I < 16; ++I) Id.Password += Alphabet[NextSecureRandom() % 62];
    return Id;
}

std::string Serialize(const Identity& Id) {
    return "# Splatoon PC online identity. Keep this file.\npid=" + FormatPid(Id.Pid) + "\npassword=" + Id.Password +
           "\n";
}

// Publishes the file only if nobody else did, so two launches cannot end up with different accounts.
bool PublishExclusive(const std::filesystem::path& Tmp, const std::filesystem::path& File) {
#if defined(_WIN32)
    return MoveFileExW(Tmp.c_str(), File.c_str(), 8) != 0;
#else
    std::error_code Ec;
    std::filesystem::create_hard_link(Tmp, File, Ec);
    return !Ec;
#endif
}

} // namespace IdentityDetail

bool IsValidIdentity(const Identity& Id) {
    if (!Id.Pid || Id.Pid > 0x7FFFFFFFu || Id.Password.size() != 16) return false;
    for (char C : Id.Password) {
        const bool Alnum = (C >= '0' && C <= '9') || (C >= 'a' && C <= 'z') || (C >= 'A' && C <= 'Z');
        if (!Alnum) return false;
    }
    return true;
}

std::optional<Identity> ParseIdentity(std::istream& In) {
    Identity Id;
    for (const auto& [Key, Value] : ParseSettingsStream(In)) {
        if (Key == "pid") {
            uint32_t Parsed = 0;
            const auto Result = std::from_chars(Value.data(), Value.data() + Value.size(), Parsed, 16);
            if (!Value.empty() && Result.ec == std::errc{} && Result.ptr == Value.data() + Value.size())
                Id.Pid = Parsed;
        } else if (Key == "password") {
            Id.Password = Value;
        }
    }
    return IsValidIdentity(Id) ? std::optional<Identity>(Id) : std::nullopt;
}

Identity LoadOrCreateIdentity(const std::filesystem::path& File) {
    std::error_code Ec;
    if (std::filesystem::exists(File, Ec)) {
        std::ifstream In(File);
        if (In) {
            if (auto Id = ParseIdentity(In)) return *Id;
        }
        throw std::runtime_error("Online identity is unreadable or corrupt: " + File.string());
    }
    if (Ec) throw std::runtime_error("Cannot inspect online identity: " + File.string());

    const Identity Id = IdentityDetail::CreateRandomIdentity();
    if (!File.parent_path().empty()) std::filesystem::create_directories(File.parent_path(), Ec);

    char Suffix[48];
    std::snprintf(Suffix, sizeof(Suffix), ".tmp.%016llx",
                  static_cast<unsigned long long>(IdentityDetail::NextSecureRandom()));
    std::filesystem::path Tmp = File;
    Tmp += Suffix;

    {
        std::ofstream Out(Tmp, std::ios::binary | std::ios::trunc);
        if (!Out || !(Out << IdentityDetail::Serialize(Id)) || !Out.flush())
            throw std::runtime_error("Cannot persist online identity: " + Tmp.string());
    }

    const bool Published = IdentityDetail::PublishExclusive(Tmp, File);
    std::filesystem::remove(Tmp, Ec);
    if (Published) return Id;

    // Another process won the race: use its identity.
    std::ifstream Existing(File);
    if (Existing) {
        if (auto Winner = ParseIdentity(Existing)) return *Winner;
    }
    throw std::runtime_error("Cannot publish online identity: " + File.string());
}

std::string FormatPid(uint32_t Pid) {
    char Buffer[16];
    std::snprintf(Buffer, sizeof(Buffer), "%08x", Pid);
    return Buffer;
}

std::string FormatPidPrefixed(uint32_t Pid) {
    return "0x" + FormatPid(Pid);
}

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer
