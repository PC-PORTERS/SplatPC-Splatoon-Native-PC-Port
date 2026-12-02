#pragma once

#include "Backends/Vulkan/VkInternalSync.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkMemory.hpp"
#include "Backends/Vulkan/VkSync.hpp"

#include <array>
#include <deque>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace SplatPortEngine::Renderer::Vulkan {
struct Image;
}

namespace SplatPortEngine::Renderer::Vulkan::Detail {

struct DeviceState {
    SDL_Window* Window{nullptr};
    VkInstance Instance{VK_NULL_HANDLE};
    VkDebugUtilsMessengerEXT Messenger{VK_NULL_HANDLE};
    VkPhysicalDevice Physical{VK_NULL_HANDLE};
    VkDevice Device{VK_NULL_HANDLE};
    VkQueue Queue{VK_NULL_HANDLE};
    uint32_t QueueFamily{0};
    VkSurfaceKHR Surface{VK_NULL_HANDLE};
    VkPhysicalDeviceMemoryProperties MemoryProps{};
    DeviceCaps Caps{};
    std::unordered_map<VkFormat, VkFormatProperties> FormatProps;
    bool Ready{false};
    bool DebugUtils{false};

    std::mutex QueueMutex;
    std::mutex ValidationMutex;
    uint64_t ValidationErrors{0};
    uint64_t ValidationWarnings{0};
    std::string LastValidationError;
};

struct SyncState {
    VkSemaphore Timeline{VK_NULL_HANDLE};
    uint64_t NextSerial{1};
    uint64_t Completed{0};
    VkCommandPool CommandPool{VK_NULL_HANDLE};
    std::deque<PooledCommand> FreeCommands;
    std::vector<PooledCommand> PendingCommands;
    VkCommandBuffer Current{VK_NULL_HANDLE};
    VkCommandBuffer Prologue{VK_NULL_HANDLE};
    bool Recorded{false};
    bool Dirty{false};
    VkPipelineStageFlags2 DirtyStage{0};
    VkAccessFlags2 DirtyAccess{0};
    uint64_t Submissions{0};
    uint64_t Barriers{0};
    std::deque<DeferredEntry> Deferred;
    void (*BeforeEnd)(){nullptr};
    void (*AfterSubmit)(uint64_t){nullptr};
    void (*LeaveRendering)(){nullptr};
};

struct SwapchainState {
    VkSwapchainKHR Handle{VK_NULL_HANDLE};
    VkFormat Format{VK_FORMAT_UNDEFINED};
    VkExtent2D Extent{};
    std::vector<VkImage> Images;
    std::vector<VkImageView> Views;
    std::vector<VkSemaphore> Rendered;
    std::array<VkSemaphore, 3> Acquired{};
    std::array<uint64_t, 3> SlotSerial{};
    unsigned Slot{0};
    VkPresentModeKHR Mode{VK_PRESENT_MODE_FIFO_KHR};
    bool Gsync{false};

    uint64_t PresentCount{0};
    bool CapturePresents{false};
    std::vector<uint8_t> LastPresent;
    uint32_t LastPresentWidth{0};
    uint32_t LastPresentHeight{0};
};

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
