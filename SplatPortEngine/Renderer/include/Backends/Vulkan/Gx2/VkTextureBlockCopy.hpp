#pragma once

#include "Backends/Vulkan/Gx2/RenderInternal.hpp"

#include <cstdint>
#include <vector>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

struct CompressedSliceCopy {
    ColorTarget* Cb;
    uint32_t Mip;
    uint32_t Slice;
    bool BlockEnc;
};

void CopyCompressedAliasSlices(TextureEntry& Entry, const std::vector<CompressedSliceCopy>& Copies, uint32_t W,
                               uint32_t H, uint32_t Block);

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
