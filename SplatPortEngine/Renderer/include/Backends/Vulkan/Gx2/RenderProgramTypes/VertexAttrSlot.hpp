#pragma once

#include "Gx2/R700VulkanInterface.hpp"

#include <cstdint>

namespace SplatPortEngine::Renderer::Backends::Gx2 {

struct VertexAttrSlot {
    uint32_t Location{0};
    VkFormat Format{VK_FORMAT_UNDEFINED};
    uint32_t Stride{0};
    uint32_t Rate{0};
    uint32_t Divisor{1};
};

} // namespace SplatPortEngine::Renderer::Backends::Gx2
