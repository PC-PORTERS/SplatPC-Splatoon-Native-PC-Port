#pragma once

#include "Backends/Vulkan/VkMemory.hpp"

#include <cstdint>
#include <functional>

namespace SplatPortEngine::Renderer::Vulkan {

class CommandBatchScope {
public:
    CommandBatchScope();
    ~CommandBatchScope();
    CommandBatchScope(const CommandBatchScope&) = delete;
    CommandBatchScope& operator=(const CommandBatchScope&) = delete;

private:
    bool Active{false};
};

uint64_t GetRecordingSerial();
uint64_t GetCompletedSerial();
uint64_t GetKnownCompletedSerial();
bool WaitSerial(uint64_t Serial, uint64_t TimeoutNs = UINT64_MAX);

void DeferCleanup(std::function<void()> Fn);
void QueueDeferredCleanup(std::function<void()> Fn);
void FlushQueuedDeferredCleanups();
void DrainDeferredCleanups();
void RetainUntilCurrentSubmission(uint64_t SinceSerial);

VkCommandBuffer GetCommandBuffer();
VkCommandBuffer GetPrologueCommandBuffer();
bool HasRecordedCommands();

bool BeginCommandBatch();
void EndCommandBatch();

void SetSubmitHooks(void (*BeforeEnd)(), void (*AfterSubmit)(uint64_t Serial));
void SetLeaveRenderingHook(void (*Leave)());
void LeaveActiveRendering();

uint64_t SubmitCommands(bool Wait);
uint64_t SubmitWithSemaphores(const VkSemaphore* WaitSemaphore, VkPipelineStageFlags2 WaitStage,
                              const VkSemaphore* SignalSemaphore);
bool FinishCommands();
uint64_t GetSubmissionCount();

void NoteGpuWrite(VkPipelineStageFlags2 Stage = VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT |
                                                VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                  VkAccessFlags2 Access = VK_ACCESS_2_MEMORY_WRITE_BIT);
bool IsGpuDirty();
void BarrierFor(VkPipelineStageFlags2 DstStage, VkAccessFlags2 DstAccess);
void BarrierIfDirty();
void BarrierIfDirtyFor(VkPipelineStageFlags2 DstStage, VkAccessFlags2 DstAccess);
void FullBarrier();
uint64_t GetBarrierCount();

} // namespace SplatPortEngine::Renderer::Vulkan
