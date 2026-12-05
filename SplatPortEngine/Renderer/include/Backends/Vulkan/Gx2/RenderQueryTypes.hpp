#pragma once

#include "Backends/Vulkan/Gx2/RenderFormatTypes.hpp"

#include <cstdint>
#include <memory>
#include <vector>

namespace SplatPortEngine::Renderer::Backends::Gx2 {

struct QuerySegment {
    std::vector<uint32_t> Indices;
    uint64_t Samples{0};
    uint64_t Serial{0};
    bool Ready{false};
    bool Closed{false};

    ~QuerySegment();
};

struct NativeQuery {
    uint8_t* Mem{nullptr};
    uint32_t Address{0};
    uint32_t Type{0};
    bool Open{false};
    bool Ended{false};
    bool Published{false};
    std::vector<std::shared_ptr<QuerySegment>> Segments;
};

struct SamplerSlotState {
    TexParams Params{};
    uint64_t Generation{1};
    VkSampler CachedSampler{VK_NULL_HANDLE};
    bool CachedShadow{false};
    bool CachedInteger{false};
    bool Valid{false};
};

} // namespace SplatPortEngine::Renderer::Backends::Gx2
