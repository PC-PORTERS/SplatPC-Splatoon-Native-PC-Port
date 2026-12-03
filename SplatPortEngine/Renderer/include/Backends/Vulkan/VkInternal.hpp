#pragma once

#include "Backends/Vulkan/VkInternalSync.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkMemory.hpp"
#include "Backends/Vulkan/VkSync.hpp"

#include "Backends/Vulkan/VkInternal/DeviceState.hpp"
#include "Backends/Vulkan/VkInternal/SyncState.hpp"
#include "Backends/Vulkan/VkInternal/SwapchainState.hpp"

#include <array>
#include <deque>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace SplatPortEngine::Renderer::Vulkan {
struct Image;
}

namespace SplatPortEngine::Renderer::Vulkan::Detail {

DeviceState& GetDeviceState();
SyncState& GetSyncState();
SwapchainState& GetSwapState();

bool HasExtension(const std::vector<VkExtensionProperties>& Extensions, const char* Name);
void AppendValidationLayerIfAvailable(std::vector<const char*>& Layers);
const char* FindMissingRequiredFeature(const VkPhysicalDeviceFeatures& Core,
                                       const VkPhysicalDeviceVulkan12Features& V12,
                                       const VkPhysicalDeviceVulkan13Features& V13);
bool PickPhysicalAndLogicalDevice(DeviceState& S, bool NativeDepth);
bool CreateLogicalDeviceForSelectedGpu(DeviceState& S, bool NativeDepth);

void InitSyncObjects(VkDevice Device, uint32_t QueueFamily);
void ShutdownSyncObjects(VkDevice Device);
void ShutdownAllocatorPools(VkDevice Device);
void ShutdownUploadChunks(VkDevice Device);
void ShutdownSamplerAndImageCounters(VkDevice Device);
void ResetImageCounters();
void PollCompletedSubmissions();
void QueueUploadFlush(const Allocation& Alloc, VkDeviceSize Offset, VkDeviceSize Bytes);
void DrainUploadFlushes(VkDevice Device);
void MarkActiveUploadChunkSerial(uint64_t Serial);
void RetainUploadChunksSince(uint64_t SinceSerial);
VkCommandBuffer BeginCommandBufferInternal();
void DestroySwapchainObjects(bool KeepHandle);
bool CanPresentDraw(const Image& Source);
bool TryPresentDraw(VkCommandBuffer Cb, VkImageView TargetView, VkFormat TargetFormat, VkExtent2D Extent, Image& Source,
                    uint32_t Width, uint32_t Height);
void DestroyPresentBlit();

} // namespace SplatPortEngine::Renderer::Vulkan::Detail
