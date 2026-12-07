#pragma once

#include "Backends/Vulkan/Gx2/RenderFormatTypes.hpp"

#include <cstdint>

namespace SplatPortEngine::Renderer::Backends::Gx2 {

struct AliasWatch {
    const ::SplatPortEngine::Renderer::Vulkan::Image* Img{nullptr};
    const bool* PendingA{nullptr};
    const bool* PendingB{nullptr};
    uint64_t Gen{0};
};

} // namespace SplatPortEngine::Renderer::Backends::Gx2
