#pragma once

#include "Backends/Vulkan/Gx2/RenderFormatTypes.hpp"

#include <cstdint>

namespace SplatPortEngine::Renderer::Backends::Gx2 {

struct DepthTarget;

struct ColorTarget {
    ::SplatPortEngine::Renderer::Vulkan::Image Img{};
    TexObject Tex{};
    uint32_t Width{0};
    uint32_t Height{0};
    uint32_t Gx2Format{0};
    VkFormatInfo Fmt{};
    uint32_t Id{0};
    bool PendingClear{false};
    VkClearColorValue PendingClearColor{};
    DepthTarget* DepthAliasSource{nullptr};
    uint64_t DepthAliasSrcGen{0};
    uint64_t DepthAliasDstGen{0};
};

} // namespace SplatPortEngine::Renderer::Backends::Gx2
