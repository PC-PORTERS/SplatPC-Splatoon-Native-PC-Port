#pragma once

#include "Utils/Binary.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <span>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace SplatPortEngine::Runtime::ControlDefaults {

inline constexpr size_t SaveSize = 0xD280u;
inline constexpr size_t ChecksumOffset = 0x08u;
inline constexpr size_t PayloadOffset = 0x10u;
inline constexpr size_t SensitivityOffset = 0x14u;
inline constexpr uint32_t NeutralSensitivityBits = 0u;
inline constexpr uint32_t TutorialSensitivityBits = 0xBE4CCCCDu;

enum class FileResult { Unchanged, Updated, Failed };

inline uint32_t ReadBe32(const uint8_t* Bytes) {
    return Utils::ReadBe32(Bytes);
}

inline void WriteBe32(uint8_t* Bytes, uint32_t Value) {
    Utils::WriteBe32(Bytes, Value);
}

inline uint32_t ComputeCrc32(std::span<const uint8_t> Bytes) {
    return Utils::Crc32(Bytes);
}

inline bool PatchImage(std::span<uint8_t> Image) {
    if (Image.size() != SaveSize || ReadBe32(Image.data() + 4) != 6u) return false;
    if (ReadBe32(Image.data() + SensitivityOffset) == NeutralSensitivityBits) return false;
    if (ReadBe32(Image.data() + ChecksumOffset) != ComputeCrc32(Image.subspan(PayloadOffset))) return false;
    WriteBe32(Image.data() + SensitivityOffset, NeutralSensitivityBits);
    WriteBe32(Image.data() + ChecksumOffset, ComputeCrc32(Image.subspan(PayloadOffset)));
    return true;
}

FileResult ApplySaveFile(const std::filesystem::path& Path) noexcept;
int ActiveSceneType(uint8_t* Mem, int* Id = nullptr);
void ApplyLiveControls(uint8_t* Mem);

} // namespace SplatPortEngine::Runtime::ControlDefaults
