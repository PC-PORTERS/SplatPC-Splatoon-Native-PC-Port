#pragma once

#ifndef VK_NO_PROTOTYPES
#define VK_NO_PROTOTYPES
#endif
#include <volk.h>

#include <cstdint>

struct SDL_Window;
struct ImDrawData;

namespace SplatPortEngine::Renderer::Ui {

bool EnsureOverlayReady(SDL_Window* Window, VkInstance Instance, VkPhysicalDevice Physical, VkDevice Device,
                        uint32_t QueueFamily, VkQueue Queue, VkFormat Format, uint32_t ImageCount);
ImDrawData* BeginOverlayFrame(VkExtent2D Extent);
bool HasOverlayDrawData(const ImDrawData* DrawData);
bool RenderOverlayDrawData(ImDrawData* DrawData, VkCommandBuffer Cb, VkImage Target, VkImageView TargetView,
                           VkExtent2D Extent, VkImageLayout CurrentLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
bool RenderOverlayDrawDataInActivePass(ImDrawData* DrawData, VkCommandBuffer Cb);
void ShutdownOverlay();

} // namespace SplatPortEngine::Renderer::Ui
