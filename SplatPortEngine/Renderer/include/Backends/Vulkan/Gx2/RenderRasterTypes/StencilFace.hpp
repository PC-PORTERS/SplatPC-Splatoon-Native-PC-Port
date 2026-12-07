#pragma once

#include "Gx2/R700VulkanInterface.hpp"

#include <cstdint>

namespace SplatPortEngine::Renderer::Backends::Gx2 {

struct StencilFace {
    VkCompareOp Func{VK_COMPARE_OP_ALWAYS};
    uint32_t Ref{0};
    uint32_t Mask{0xFFu};
    VkStencilOp Fail{VK_STENCIL_OP_KEEP};
    VkStencilOp ZFail{VK_STENCIL_OP_KEEP};
    VkStencilOp ZPass{VK_STENCIL_OP_KEEP};
    uint32_t WriteMask{0xFFu};

    bool operator==(const StencilFace&) const = default;
};

} // namespace SplatPortEngine::Renderer::Backends::Gx2
