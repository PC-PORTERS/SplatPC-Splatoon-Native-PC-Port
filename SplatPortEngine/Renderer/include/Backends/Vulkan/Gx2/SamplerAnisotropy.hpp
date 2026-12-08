#pragma once

#include <algorithm>

namespace SplatPortEngine::Renderer::Backends::Gx2::Anisotropy {

// Computes effective VkSampler maxAnisotropy (1.0f = disabled) given guest
// sampler parameters and an optional forced override (0 = game default, 2/4/8/16).
// Forced AF only applies to eligible mipmapped linear color samplers
// (never integer, shadow/compare, or nearest-filtered UI/LUT samplers).
inline float EffectiveAnisotropy(float GuestAnisotropy, bool Mipmapped, bool LinearFilter, bool Shadow, bool Integer,
                                 int ForcedAf, bool DeviceSupportsAnisotropy, float DeviceMaxAnisotropy) {
    if (!DeviceSupportsAnisotropy || Integer || DeviceMaxAnisotropy <= 1.0f) return 1.0f;
    float Level = std::clamp(GuestAnisotropy, 1.0f, DeviceMaxAnisotropy);
    if (ForcedAf > 1 && Mipmapped && LinearFilter && !Shadow) {
        Level = std::max(Level, std::min(static_cast<float>(ForcedAf), DeviceMaxAnisotropy));
    }
    return Level > 1.0f ? Level : 1.0f;
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Anisotropy
