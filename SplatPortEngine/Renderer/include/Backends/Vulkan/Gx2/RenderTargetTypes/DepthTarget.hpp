#pragma once

#include "Backends/Vulkan/Gx2/RenderFormatTypes.hpp"

#include <cstdint>

namespace SplatPortEngine::Renderer::Backends::Gx2 {

struct DepthTarget {
    ::SplatPortEngine::Renderer::Vulkan::Image Img{};
    TexObject Tex{};
    uint32_t Width{0};
    uint32_t Height{0};
    uint32_t Gx2Format{0};
    VkFormat Format{VK_FORMAT_D32_SFLOAT};
    bool Stencil{false};
    uint32_t Id{0};
    bool PendingDepthClear{false};
    bool PendingStencilClear{false};
    float PendingClearDepth{0.0f};
    uint32_t PendingClearStencil{0};
};

} // namespace SplatPortEngine::Renderer::Backends::Gx2
