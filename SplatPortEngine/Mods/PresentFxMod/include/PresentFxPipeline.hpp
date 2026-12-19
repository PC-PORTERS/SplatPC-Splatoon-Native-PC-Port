#pragma once

#include "SplatModApi.hpp"

#include <volk.h>

#include <cstdint>

namespace SplatPortEngine::Mods::PresentFx {

struct FxImage {
    VkImage Handle{VK_NULL_HANDLE};
    VkDeviceMemory Memory{VK_NULL_HANDLE};
    VkImageView View{VK_NULL_HANDLE};
    uint32_t Width{0u};
    uint32_t Height{0u};
    bool Initialized{false};
};

bool EnsureFxImage(VkDevice Device, VkPhysicalDevice PhysicalDevice, FxImage& Img, uint32_t Width, uint32_t Height);
void DestroyFxImage(VkDevice Device, FxImage& Img);

void OnVulkanInit(const SplatModVulkanContext* Ctx, void* User);
bool OnVulkanPresent(const SplatModPresentInfo* Info, SplatModPresentOutput* Out, void* User);
void OnVulkanShutdown(void* User);

} // namespace SplatPortEngine::Mods::PresentFx
