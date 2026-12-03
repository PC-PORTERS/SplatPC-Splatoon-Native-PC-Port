#pragma once

#include "Backends/Vulkan/VkMemory.hpp"

#include <array>
#include <cstdint>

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

} // namespace SplatPortEngine::Renderer::Backends::Gx2
