#pragma once

#include "Backends/Vulkan/VkMemory.hpp"

#include <cstdint>

namespace SplatPortEngine::Renderer::Backends::Gx2 {

struct CachedAttrEntry {
    uint32_t Location{0};
    uint32_t Buffer{0};
    uint32_t Offset{0};
    uint32_t Divisor{0};
    uint32_t GuestFormat{0};
    VkFormat Format{VK_FORMAT_UNDEFINED};
    bool PerInstance{false};
    bool Imported{false};
};

} // namespace SplatPortEngine::Renderer::Backends::Gx2
