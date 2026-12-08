#pragma once

#include "Gx2/R700VulkanInterface.hpp"

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace SplatPortEngine::Renderer::Gx2 {

inline constexpr uint32_t TranslationMagic = 0x4C544252u; // "RBTL"
inline constexpr uint32_t TranslationVersionGlsl = 4u;
inline constexpr uint32_t TranslationVersionSpirvOnly = 5u;

struct SpirvStageKey {
    uint64_t A{0};
    uint64_t B{0};
    uint64_t Size{0};
    uint32_t Stage{0};

    bool IsValid() const { return Size != 0u && Stage != 0u; }
    bool operator==(const SpirvStageKey& Other) const = default;
};

struct TranslationBlobData {
    uint32_t Version{TranslationVersionGlsl};
    uint64_t Key{0};
    std::string VsGlsl;
    std::string PsGlsl;
    std::array<SpirvStageKey, 3> SpirvKeys{}; // [0]=VS, [1]=PS, [2]=GS (Rect)
    std::array<R700TranslationInfo, 2> Info{};

    bool IsSpirvOnly() const { return Version == TranslationVersionSpirvOnly; }
};

std::vector<uint8_t> SerializeTranslationBlobGlsl(uint64_t Key, const std::string& Vs, const std::string& Ps,
                                                  const std::array<R700TranslationInfo, 2>& Info);

std::vector<uint8_t> SerializeTranslationBlobSpirvOnly(uint64_t Key, const std::array<SpirvStageKey, 3>& SpirvKeys,
                                                       const std::array<R700TranslationInfo, 2>& Info);

bool ParseTranslationBlob(std::span<const uint8_t> Bytes, uint64_t ExpectedKey, bool AllowZeroKey,
                          TranslationBlobData& Out);

} // namespace SplatPortEngine::Renderer::Gx2
