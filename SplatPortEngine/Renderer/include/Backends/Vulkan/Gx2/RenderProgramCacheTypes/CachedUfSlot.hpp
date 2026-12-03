#pragma once

#include "Backends/Vulkan/VkMemory.hpp"

#include <cstdint>
#include <string>

namespace SplatPortEngine::Renderer::Backends::Gx2 {

struct CachedUfSlot {
    std::string Bytes;
    ::SplatPortEngine::Renderer::Vulkan::UploadSpan Span{};
    uint64_t ReservedSerial{0};
};

} // namespace SplatPortEngine::Renderer::Backends::Gx2
