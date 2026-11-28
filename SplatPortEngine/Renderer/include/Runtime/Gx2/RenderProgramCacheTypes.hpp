#pragma once

#include "Vulkan/VkMemory.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace SplatPortEngine::Renderer::Gx2 {

struct CachedUfSlot {
    std::string Bytes;
    Vulkan::UploadSpan Span{};
    uint64_t ReservedSerial{0};
};

struct CachedAttrEntry {
    uint32_t Location{0};
    uint32_t Buffer{0};
    uint32_t Offset{0};
    uint32_t Divisor{0};
    uint32_t GuestFormat{0};
    VkFormat Format{VK_FORMAT_UNDEFINED};
    bool PerInstance{false};
};

struct CachedAttrPlan {
    uint64_t Revision{0};
    uint32_t InputLimit{0};
    uint32_t UsedSlots{0};
    std::array<uint32_t, 32> Imports{};
    std::vector<CachedAttrEntry> Attributes;
    bool Valid{false};
};

} // namespace SplatPortEngine::Renderer::Gx2
