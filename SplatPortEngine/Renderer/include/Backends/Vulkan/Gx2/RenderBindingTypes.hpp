#pragma once

#include "Gx2/Surface.hpp"
#include "Backends/Vulkan/VkMemory.hpp"

#include <array>
#include <cstdint>
#include <vector>

namespace SplatPortEngine::Renderer::Backends::Gx2 {

struct BoundTexture {
    uint32_t Address{0};
    std::array<uint8_t, Renderer::Gx2::SurfaceOffset::SizeOf + 0x28> Descriptor{};
};

struct AttribBufferState {
    uint32_t GuestAddr{0};
    uint32_t Size{0};
    uint32_t Stride{0};
};

struct UniformBlockState {
    uint32_t Address{0};
    uint32_t Size{0};
    const uint8_t* UploadedMem{nullptr};
    uint32_t UploadedAddress{0};
    uint32_t UploadedSize{0};
    uint64_t Written{0};
    bool Uploaded{false};
    std::vector<uint8_t> UploadedBytes;
    ::SplatPortEngine::Renderer::Vulkan::UploadSpan Span{};
};

} // namespace SplatPortEngine::Renderer::Backends::Gx2
