#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace SplatPortEngine::Mods::Atmosphere {

struct MaterialResponse {
    uint64_t AlbedoHash{0};
    std::array<float, 3> OriginalAlbedo{};
    std::array<float, 3> OriginalSpecular{};
    std::array<float, 3> Albedo{};
    std::array<float, 3> Specular{};
    float OriginalIntensity{0.0f};
    float OriginalRoughness{0.0f};
    float Intensity{0.0f};
    float Roughness{0.0f};
    float NormalWeight{0.0f};
};

const MaterialResponse* FindMaterialResponse(uint64_t Hash);
unsigned DetectMaterialLayout(std::span<const uint8_t> Bytes, const MaterialResponse& Response);
bool ApplyMaterialRange(std::span<uint8_t> Bytes, size_t SourceOffset, const MaterialResponse& Response,
                        unsigned Scale);
bool ApplyMaterialResponse(std::span<uint8_t> Bytes, const MaterialResponse& Response);

} // namespace SplatPortEngine::Mods::Atmosphere
