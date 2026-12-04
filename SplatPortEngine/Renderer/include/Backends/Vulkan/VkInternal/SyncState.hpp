#pragma once

#include "Backends/Vulkan/VkInternalSync.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkImages.hpp"
#include "Backends/Vulkan/VkMemory.hpp"
#include "Backends/Vulkan/VkSync.hpp"

#include <cstdint>
#include <deque>
#include <vector>

namespace SplatPortEngine::Renderer::Vulkan::Detail {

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
    bool PrologueDirty{false};
    VkPipelineStageFlags2 DirtyStage{0};
    VkAccessFlags2 DirtyAccess{0};
    std::vector<Image*> PendingWriteImages;
    uint64_t Submissions{0};
    uint64_t Barriers{0};
    std::deque<DeferredEntry> Deferred;
    void (*BeforeEnd)(){nullptr};
    void (*AfterSubmit)(uint64_t){nullptr};
    void (*LeaveRendering)(){nullptr};
};

} // namespace SplatPortEngine::Renderer::Vulkan::Detail
