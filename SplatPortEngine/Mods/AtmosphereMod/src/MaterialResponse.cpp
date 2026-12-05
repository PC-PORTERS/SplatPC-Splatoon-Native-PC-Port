#include "MaterialResponse.hpp"

#include <cmath>
#include <cstring>

namespace SplatPortEngine::Mods::Atmosphere {

static constexpr MaterialResponse PlazaMaterialResponses[] = {
    {0xfa033aacc6c5430dull,
     {0.30f, 0.32f, 0.0f},
     {0.98f, 0.98f, 0.22f},
     {0.35f, 0.28f, 0.12f},
     {0.65f, 0.66f, 0.64f},
     0.4f,
     0.5f,
     0.30f,
     0.62f,
     0.7f},
    {0x64a69a11cbe244d2ull,
     {0.53f, 0.57f, 0.0f},
     {0.98f, 0.98f, 0.22f},
     {0.58f, 0.50f, 0.20f},
     {0.65f, 0.66f, 0.64f},
     0.4f,
     0.75f,
     0.30f,
     0.68f,
     0.7f},
    {0x7d7003200cb4e2ddull,
     {0.84f, 1.0f, 1.0f},
     {0.9f, 1.0f, 1.0f},
     {0.84f, 0.94f, 0.93f},
     {0.8f, 0.8f, 0.8f},
     1.0f,
     0.46f,
     0.7f,
     0.65f,
     0.8f},
    {0x3f5b42d3a7972341ull,
     {0.44f, 0.48f, 0.44f},
     {1.0f, 1.0f, 1.0f},
     {0.48f, 0.49f, 0.47f},
     {1.0f, 1.0f, 1.0f},
     0.54f,
     0.54f,
     0.40f,
     0.75f,
     0.75f},
};

static float ReadMaterialFloat(std::span<const uint8_t> Bytes, size_t At) {
    float Value = 0.0f;
    std::memcpy(&Value, Bytes.data() + At, 4);
    return Value;
}

const MaterialResponse* FindMaterialResponse(uint64_t Hash) {
    for (const auto& Entry : PlazaMaterialResponses) {
        if (Entry.AlbedoHash == Hash) return &Entry;
    }
    return nullptr;
}

unsigned DetectMaterialLayout(std::span<const uint8_t> Bytes, const MaterialResponse& Response) {
    auto MatchesFloat = [&](size_t At, float Expected) {
        const float Val = ReadMaterialFloat(Bytes, At);
        return std::isfinite(Val) && std::abs(Val - Expected) < 1e-5f;
    };

    for (unsigned Scale : {1u, 4u}) {
        if (Bytes.size() < 420 * Scale + 4) continue;
        bool Match = true;
        for (unsigned I = 0; I < 3; ++I) {
            Match = Match && MatchesFloat(240 * Scale + I * 4, Response.OriginalAlbedo[I]) &&
                    MatchesFloat(368 * Scale + I * 4, Response.OriginalSpecular[I]);
        }
        if (Match && MatchesFloat(380 * Scale, Response.OriginalIntensity) &&
            MatchesFloat(384 * Scale, Response.OriginalRoughness) && MatchesFloat(420 * Scale, 0.5f)) {
            return Scale;
        }
    }
    return 0;
}

bool ApplyMaterialRange(std::span<uint8_t> Bytes, size_t SourceOffset, const MaterialResponse& Response,
                        unsigned Scale) {
    if (Scale != 1 && Scale != 4) return false;
    bool Changed = false;
    auto PutFloat = [&](size_t At, float Val) {
        if (At >= SourceOffset && At - SourceOffset <= Bytes.size() && 4 <= Bytes.size() - (At - SourceOffset)) {
            std::memcpy(Bytes.data() + At - SourceOffset, &Val, 4);
            Changed = true;
        }
    };

    for (unsigned I = 0; I < 3; ++I) {
        PutFloat(240 * Scale + I * 4, Response.Albedo[I]);
        PutFloat(368 * Scale + I * 4, Response.Specular[I]);
    }
    PutFloat(380 * Scale, Response.Intensity);
    PutFloat(384 * Scale, Response.Roughness);
    PutFloat(420 * Scale, Response.NormalWeight);
    return Changed;
}

bool ApplyMaterialResponse(std::span<uint8_t> Bytes, const MaterialResponse& Response) {
    const unsigned Scale = DetectMaterialLayout(Bytes, Response);
    return Scale != 0 && ApplyMaterialRange(Bytes, 0, Response, Scale);
}

} // namespace SplatPortEngine::Mods::Atmosphere
