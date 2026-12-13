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

inline bool PatchImage(std::span<uint8_t> Image) {
    if (Image.size() != SaveSize || Utils::ReadBe32(Image.data() + 4) != 6u) return false;
    if (Utils::ReadBe32(Image.data() + SensitivityOffset) == NeutralSensitivityBits) return false;
    if (Utils::ReadBe32(Image.data() + ChecksumOffset) != Utils::Crc32(Image.subspan(PayloadOffset))) return false;
    Utils::WriteBe32(Image.data() + SensitivityOffset, NeutralSensitivityBits);
    Utils::WriteBe32(Image.data() + ChecksumOffset, Utils::Crc32(Image.subspan(PayloadOffset)));
    return true;
}

FileResult ApplySaveFile(const std::filesystem::path& Path) noexcept;
int ActiveSceneType(uint8_t* Mem, int* Id = nullptr);
void ApplyLiveControls(uint8_t* Mem);

} // namespace SplatPortEngine::Runtime::ControlDefaults
