#pragma once

#include "Backends/Vulkan/Gx2/RenderProgramCacheTypes/CachedAttrEntry.hpp"

#include <array>
#include <cstdint>
#include <vector>

namespace SplatPortEngine::Renderer::Backends::Gx2 {

struct CachedAttrPlan {
    uint64_t Revision{0};
    uint64_t RegGen{UINT64_MAX};
    uint32_t InputLimit{0};
    uint32_t UsedSlots{0};
    std::array<uint32_t, 32> Imports{};
    std::array<bool, 256> ImportedSemantics{};
    std::vector<CachedAttrEntry> Attributes;
    bool Valid{false};
};

} // namespace SplatPortEngine::Renderer::Backends::Gx2
