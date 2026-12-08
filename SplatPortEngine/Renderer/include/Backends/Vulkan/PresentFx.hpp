// PresentFx.hpp - present-time post-process anti-aliasing (FXAA, SMAA)
// and spatial upscaling (FSR 1.0 EASU+RCAS, Anime4K) compute passes.
#pragma once

#include "Backends/Vulkan/VkImages.hpp"

#include <cstdint>

namespace SplatPortEngine::Renderer::Vulkan::PresentFx {

struct Output {
    const Image* Img{nullptr};
    uint32_t Width{0u};
    uint32_t Height{0u};
};

// Applies configured AA / upscaling based on active DisplayConfig settings.
// Returns {nullptr, 0, 0} when no pass needs to run (zero-overhead fast path).
Output Apply(const Image& Source, uint32_t SrcW, uint32_t SrcH, uint32_t DstW, uint32_t DstH);

// Explicit-mode overload for unit tests and deterministic benchmarks.
Output ApplyExplicit(const Image& Source, uint32_t SrcW, uint32_t SrcH, uint32_t DstW, uint32_t DstH, int AaMode,
                     int Upscaler, int SharpnessPct);

void Shutdown();

} // namespace SplatPortEngine::Renderer::Vulkan::PresentFx
