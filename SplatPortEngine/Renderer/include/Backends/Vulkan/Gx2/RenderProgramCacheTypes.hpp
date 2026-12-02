#pragma once

#include "Backends/Vulkan/VkMemory.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace SplatPortEngine::Renderer::Backends::Gx2 {

struct CachedUfFast {
    uint64_t UniformGen{UINT64_MAX};
    uint64_t RegGen{UINT64_MAX};
    uint64_t WatchBatch{0};
    float PointSize{0.0f};
    std::array<float, 2> FbScale{};
    ::SplatPortEngine::Renderer::Vulkan::UploadSpan Span{};
    uint32_t Size{0};
    int8_t MemRemap{-1};
};

struct CachedUfSlot {
    std::string Bytes;
    ::SplatPortEngine::Renderer::Vulkan::UploadSpan Span{};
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
    bool Imported{false};
};

struct CachedAttrPlan {
    uint64_t Revision{0};
    uint32_t InputLimit{0};
    uint32_t UsedSlots{0};
    std::array<uint32_t, 32> Imports{};
    std::array<bool, 256> ImportedSemantics{};
    std::vector<CachedAttrEntry> Attributes;
    bool Valid{false};
};

} // namespace SplatPortEngine::Renderer::Backends::Gx2
