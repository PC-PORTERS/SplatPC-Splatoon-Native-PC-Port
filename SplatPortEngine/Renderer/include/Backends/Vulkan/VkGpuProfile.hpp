#pragma once

#ifndef VK_NO_PROTOTYPES
#define VK_NO_PROTOTYPES
#endif
#include <volk.h>

#include <array>
#include <cstdint>

namespace SplatPortEngine::Renderer::Vulkan {

struct GpuPassSample {
    uint32_t FboId{0};
    uint16_t Width{0};
    uint16_t Height{0};
    bool DepthOnly{false};
    uint32_t Draws{0};
    uint64_t GpuNs{0};
};

struct GpuFrameSnapshot {
    uint64_t TotalGpuNs{0};
    uint64_t PassGpuNs{0};
    uint32_t PassCount{0};
    std::array<GpuPassSample, 5> TopPasses{};
    bool Supported{false};
};

namespace Detail {
void NoteGpuSubmitBegin(VkCommandBuffer Cb);
void NoteGpuSubmitEnd(VkCommandBuffer Cb, uint64_t Serial);
void HarvestGpuProfile(uint64_t CompletedSerial);
void ShutdownGpuProfile(VkDevice Device);
} // namespace Detail

void BeginGpuPass(VkCommandBuffer Cb, uint32_t FboId, uint16_t Width, uint16_t Height, bool DepthOnly);
void CountGpuPassDraw();
void EndGpuPass(VkCommandBuffer Cb);
GpuFrameSnapshot GetLastGpuFrameSnapshot();

} // namespace SplatPortEngine::Renderer::Vulkan
