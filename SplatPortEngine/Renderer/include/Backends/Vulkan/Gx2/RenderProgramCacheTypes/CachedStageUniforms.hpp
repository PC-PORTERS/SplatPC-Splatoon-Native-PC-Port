#pragma once

#include "Backends/Vulkan/VkMemory.hpp"

#include <array>
#include <cstdint>

namespace SplatPortEngine::Renderer::Backends::Gx2 {

struct CachedStageBufferWrite {
    VkBuffer Handle{VK_NULL_HANDLE};
    VkDeviceSize Offset{0};
    VkDeviceSize Range{0};
    uint32_t Binding{0};
};

struct CachedStageUniforms {
    bool Valid{false};
    const uint8_t* Mem{nullptr};
    uint64_t Serial{0};
    uint64_t BatchId{0};
    uint64_t GuestWriteSeq{0};
    uint64_t BankUniformGen{0};
    uint64_t UboInvGen{0};
    uint64_t UfGenWant{0};
    uint64_t UfRegGen{0};
    uint64_t TexGen{0};
    uint64_t ColorRev{0};
    uint64_t DepthRev{0};
    uint64_t ImgWriteGen{0};
    float PointSize{0.0f};
    std::array<float, 2> FbScale{1.0f, 1.0f};
    uint64_t UboHash{0};
    uint32_t Count{0};
    std::array<CachedStageBufferWrite, 17> Buffers{};
};

} // namespace SplatPortEngine::Renderer::Backends::Gx2
