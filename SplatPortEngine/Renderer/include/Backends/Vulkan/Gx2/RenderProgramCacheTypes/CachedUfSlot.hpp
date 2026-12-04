#pragma once

#include "Backends/Vulkan/VkBufferSlab.hpp"
#include "Backends/Vulkan/VkMemory.hpp"

#include <cstdint>
#include <string>

namespace SplatPortEngine::Renderer::Backends::Gx2 {

struct CachedUfSlot {
    std::string Bytes;
    ::SplatPortEngine::Renderer::Vulkan::UploadSpan Span{};
    ::SplatPortEngine::Renderer::Vulkan::SlabAlloc Slab{};
    uint64_t Hash{0};
    uint64_t ReservedSerial{0};
    uint16_t StableHits{0};
};

} // namespace SplatPortEngine::Renderer::Backends::Gx2
