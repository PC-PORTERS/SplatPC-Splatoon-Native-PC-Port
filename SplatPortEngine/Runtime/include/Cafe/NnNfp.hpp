#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>

struct CPUState;

namespace SplatPortEngine::Runtime::Cafe {

enum class NfpState : uint32_t {
    Uninitialized = 0,
    Initialized = 1,
    Searching = 2,
    Found = 3,
    Removed = 4,
    Mounted = 5
};

inline constexpr uint32_t NfpResultBase = 0xA1B00000u;
inline constexpr uint32_t NfpResultInvalidState = NfpResultBase | 0x06400u;
inline constexpr uint32_t NfpResultInvalidTag = NfpResultBase | 0x0C800u;
inline constexpr uint32_t NfpResultSystemError = NfpResultBase | 0x3E880u;

inline constexpr uint32_t NfpTagInfoSize = 0x54u;
inline constexpr uint32_t NfpCommonInfoSize = 0x40u;
inline constexpr uint32_t NfpRegisterInfoSize = 0xA8u;
inline constexpr uint32_t NfpSettingsArgsInSize = 0x164u;
inline constexpr uint32_t NfpNicknameMax = 10u;
inline constexpr size_t NfpDumpMinSize = 532u;

struct NfpTag {
    std::array<uint8_t, 7> Uid{};
    std::array<uint8_t, 8> Id{};
    std::array<uint8_t, 2> WriteCounter{};
    std::u16string Nickname;
};

// Validates an NTAG215 amiibo dump; returns false with Error set on failure.
bool NfpParseDump(std::span<const uint8_t> Data, std::u16string_view Nickname, NfpTag& Tag, std::string& Error);
bool NfpLoadDump(const std::filesystem::path& Path, NfpTag& Tag, std::string& Error);

// Big-endian guest structure encoders exposed for testing.
std::array<uint8_t, NfpTagInfoSize> NfpTagInfo(const NfpTag& Tag);
std::array<uint8_t, NfpCommonInfoSize> NfpCommonInfo(const NfpTag& Tag);
std::array<uint8_t, NfpRegisterInfoSize> NfpRegisterInfo(const NfpTag& Tag);
uint32_t NfpErrorCode(uint32_t Result);

// UI and touchpoint helpers.
NfpState NfpGetState();
bool NfpIsSearching();
bool NfpConsumeSearchStarted();
bool NfpTouch(const NfpTag& Tag);
void NfpResetForTests();

void RegisterNnNfp(CPUState* Cpu);

} // namespace SplatPortEngine::Runtime::Cafe
