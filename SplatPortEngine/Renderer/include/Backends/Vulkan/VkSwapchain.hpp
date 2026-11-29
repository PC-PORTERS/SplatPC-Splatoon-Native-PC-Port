#pragma once

#include "Backends/Vulkan/VkImages.hpp"

#include <cstdint>
#include <vector>

namespace SplatPortEngine::Renderer::Vulkan {

bool HasSwapchainSurface();
bool CreateOrRecreateSwapchain();
void DestroySwapchain();
bool PresentImage(Image& Source, uint32_t Width, uint32_t Height);
uint64_t GetPresentCount();
VkPresentModeKHR GetPresentMode();

bool SetCapturePresents(bool Enable);
bool GetLastPresent(std::vector<uint8_t>& OutRgba, uint32_t& OutWidth, uint32_t& OutHeight);

} // namespace SplatPortEngine::Renderer::Vulkan
