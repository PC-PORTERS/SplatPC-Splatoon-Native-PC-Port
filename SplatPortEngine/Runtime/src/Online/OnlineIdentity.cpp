#include "Online/OnlineIdentity.hpp"
#include "Online/OnlineSettings.hpp"
#include "Utils.hpp"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <cstring>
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
#pragma comment(lib, "bcrypt.lib")
#endif

namespace SplatPortEngine::Runtime::Online {

bool IsValidIdentity(const Identity& Id) {
    if (!Id.Pid || Id.Pid > 0x7FFFFFFFu || Id.Password.size() != 16) return false;
    for (char C : Id.Password) {
        if (!((C >= '0' && C <= '9') || (C >= 'a' && C <= 'z') || (C >= 'A' && C <= 'Z'))) return false;
    }
    return true;
}

std::optional<Identity> ParseIdentity(std::istream& In) {
    Identity Id;
    for (const auto& [K, V] : ParseSettingsStream(In)) {
        if (K == "pid") {
            uint32_t N = 0;
            const auto R = std::from_chars(V.data(), V.data() + V.size(), N, 16);
            if (!V.empty() && R.ec == std::errc{} && R.ptr == V.data() + V.size()) Id.Pid = N;
        } else if (K == "password") {
            Id.Password = V;
        }
    }
    return IsValidIdentity(Id) ? std::optional<Identity>(Id) : std::nullopt;
}

static uint64_t NextSecureRandom() {
    uint64_t Value = 0;
#if defined(_WIN32)
    if (BCryptGenRandom(nullptr, reinterpret_cast<unsigned char*>(&Value), sizeof(Value), 2) < 0)
        throw std::runtime_error("OS random generator failed");
#else
    std::random_device Dev;
    Value = (uint64_t(Dev()) << 32) ^ Dev();
#endif
    return Value;
}

static Identity CreateRandomIdentity(uint32_t PidBase, uint32_t PidSpan) {
    static constexpr char Alphabet[] = "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
    Identity Id;
    Id.Pid = PidBase + static_cast<uint32_t>(NextSecureRandom() % PidSpan);
    for (int I = 0; I < 16; ++I) Id.Password += Alphabet[NextSecureRandom() % 62];
    return Id;
}

static std::string SerializeIdentity(const Identity& Id) {
    char PidBuf[16];
    std::snprintf(PidBuf, sizeof(PidBuf), "%08x", Id.Pid);
    return "# Splatoon PC online identity. Keep this file.\npid=" + std::string(PidBuf) + "\npassword=" + Id.Password +
           "\n";
}

Identity LoadOrCreateIdentity(const std::filesystem::path& File, uint32_t PidBase, uint32_t PidSpan) {
    std::error_code Ec;
    if (std::filesystem::exists(File, Ec)) {
        std::ifstream In(File);
        if (In) {
            if (auto Id = ParseIdentity(In)) return *Id;
        }
        throw std::runtime_error("Online identity is unreadable or corrupt");
    }
    if (Ec) throw std::runtime_error("Cannot inspect online identity");
    const Identity Id = CreateRandomIdentity(PidBase, PidSpan);
    char Suffix[48];
    std::snprintf(Suffix, sizeof(Suffix), ".tmp.%016llx", static_cast<unsigned long long>(NextSecureRandom()));
    auto Tmp = File;
    Tmp += Suffix;
    struct Cleanup {
        std::filesystem::path Path;
        ~Cleanup() {
            std::error_code Ignored;
            std::filesystem::remove(Path, Ignored);
        }
    } TmpGuard{Tmp};
    {
        std::ofstream Out(Tmp, std::ios::binary | std::ios::trunc);
        if (!Out || !(Out << SerializeIdentity(Id)) || !Out.flush())
            throw std::runtime_error("Cannot persist online identity");
    }
#if defined(_WIN32)
    const bool Published = MoveFileExW(Tmp.c_str(), File.c_str(), 8) != 0;
#else
    std::filesystem::create_hard_link(Tmp, File, Ec);
    const bool Published = !Ec;
#endif
    if (Published) return Id;
    std::ifstream Existing(File);
    if (Existing) {
        if (auto Winner = ParseIdentity(Existing)) return *Winner;
    }
    throw std::runtime_error("Cannot publish online identity");
}

bool ParseServerAddress(const std::string& Text, std::string& Host, uint16_t& Port) {
    const size_t Colon = Text.rfind(':');
    if (Colon == std::string::npos || !Colon || Colon + 1 == Text.size()) return false;
    const std::string CandidateHost = Text.substr(0, Colon);
    if (!Utils::IsValidIpv4(CandidateHost)) return false;
    unsigned P = 0;
    const auto R = std::from_chars(Text.data() + Colon + 1, Text.data() + Text.size(), P);
    if (R.ec != std::errc{} || R.ptr != Text.data() + Text.size() || P == 0 || P > 65535) return false;
    Host = CandidateHost;
    Port = static_cast<uint16_t>(P);
    return true;
}

std::u16string ToMiiName(const std::string& Utf8, std::u16string_view Fallback) {
    std::u16string Out;
    for (size_t I = 0; I < Utf8.size() && Out.size() < 10;) {
        const uint8_t First = static_cast<uint8_t>(Utf8[I]);
        uint32_t Cp = 0;
        size_t N = 0;
        if (First < 0x80) {
            Cp = First;
            N = 1;
        } else if (First >= 0xC2 && First <= 0xDF) {
            Cp = First & 31u;
            N = 2;
        } else if (First >= 0xE0 && First <= 0xEF) {
            Cp = First & 15u;
            N = 3;
        } else if (First >= 0xF0 && First <= 0xF4) {
            Cp = First & 7u;
            N = 4;
        } else {
            ++I;
            continue;
        }
        bool Good = I + N <= Utf8.size();
        for (size_t K = 1; Good && K < N; ++K) {
            const uint8_t C = static_cast<uint8_t>(Utf8[I + K]);
            Good = (C & 0xC0u) == 0x80u;
            Cp = (Cp << 6) | (C & 63u);
        }
        if (!Good) {
            ++I;
            continue;
        }
        I += N;
        if ((N == 2 && Cp < 0x80) || (N == 3 && Cp < 0x800) || (N == 4 && Cp < 0x10000)) continue;
        const bool Invisible = (Cp >= 0x200B && Cp <= 0x200F) || (Cp >= 0x2028 && Cp <= 0x202E) ||
                               (Cp >= 0x2066 && Cp <= 0x2069) || Cp == 0xFEFF;
        if (Cp >= 0x20 && !(Cp >= 0x7F && Cp < 0xA0) && Cp <= 0xFFFF && !(Cp >= 0xD800 && Cp <= 0xDFFF) && !Invisible)
            Out += static_cast<char16_t>(Cp);
    }
    while (!Out.empty() && Out.back() == u' ') Out.pop_back();
    if (Out.empty()) {
        for (char16_t C : Fallback) {
            if (Out.size() < 10 && C >= 0x20 && C != 0x7F && !(C >= 0xD800 && C <= 0xDFFF)) Out += C;
        }
        while (!Out.empty() && Out.back() == u' ') Out.pop_back();
    }
    return Out;
}

void FillNexToken(uint8_t* Out, std::string_view Token, std::string_view Password, std::string_view Host,
                  uint16_t Port) {
    std::memset(Out, 0, NexTokenSize);
    std::memcpy(Out + 0x000u, Token.data(), std::min<size_t>(Token.size(), 0x200u));
    std::memcpy(Out + 0x204u, Password.data(), std::min<size_t>(Password.size(), 0x40u));
    std::memcpy(Out + 0x248u, Host.data(), std::min<size_t>(Host.size(), 0x0Fu));
    Out[0x258u] = static_cast<uint8_t>(Port >> 8);
    Out[0x259u] = static_cast<uint8_t>(Port);
}

} // namespace SplatPortEngine::Runtime::Online
