#pragma once

#include "Gx2/R700VulkanInterface.hpp"

namespace SplatPortEngine::Renderer::Backends::Gx2 {

struct TargetBlendState {
    VkBlendFactor SrcRgb{VK_BLEND_FACTOR_ONE};
    VkBlendFactor DstRgb{VK_BLEND_FACTOR_ZERO};
    VkBlendFactor SrcAlpha{VK_BLEND_FACTOR_ONE};
    VkBlendFactor DstAlpha{VK_BLEND_FACTOR_ZERO};
    VkBlendOp EqRgb{VK_BLEND_OP_ADD};
    VkBlendOp EqAlpha{VK_BLEND_OP_ADD};

    bool operator==(const TargetBlendState&) const = default;
};

} // namespace SplatPortEngine::Renderer::Backends::Gx2
