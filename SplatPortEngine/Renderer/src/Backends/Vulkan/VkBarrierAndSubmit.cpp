#include "Backends/Vulkan/VkInternal.hpp"
#include "Utils.hpp"

namespace SplatPortEngine::Renderer::Vulkan {

void SetSubmitHooks(void (*BeforeEnd)(), void (*AfterSubmit)(uint64_t Serial)) {
    auto& S = Detail::GetSyncState();
    S.BeforeEnd = BeforeEnd;
    S.AfterSubmit = AfterSubmit;
}

void SetLeaveRenderingHook(void (*Leave)()) {
    Detail::GetSyncState().LeaveRendering = Leave;
}

void LeaveActiveRendering() {
    auto& S = Detail::GetSyncState();
    if (S.LeaveRendering) S.LeaveRendering();
}

uint64_t SubmitWithSemaphores(const VkSemaphore* WaitSemaphore, VkPipelineStageFlags2 WaitStage,
                              const VkSemaphore* SignalSemaphore) {
    auto& S = Detail::GetSyncState();
    if (S.Current == VK_NULL_HANDLE) GetCommandBuffer();
    if (S.BeforeEnd) S.BeforeEnd();
    vkEndCommandBuffer(S.Current);
    const uint64_t Serial = S.NextSerial++;

    VkCommandBufferSubmitInfo Cbs[2]{};
    Cbs[0].sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO;
    Cbs[1].sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO;
    uint32_t CbCount = 0u;
    if (S.Prologue != VK_NULL_HANDLE) {
        vkEndCommandBuffer(S.Prologue);
        Cbs[CbCount++].commandBuffer = S.Prologue;
        S.PendingCommands.push_back({S.Prologue, Serial});
        S.Prologue = VK_NULL_HANDLE;
    }
    Cbs[CbCount++].commandBuffer = S.Current;

    VkSemaphoreSubmitInfo Signals[2]{};
    Signals[0].sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
    Signals[1].sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
    Signals[0].semaphore = S.Timeline;
    Signals[0].value = Serial;
    Signals[0].stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    uint32_t SignalCount = 1u;
    if (SignalSemaphore) {
        Signals[1].semaphore = *SignalSemaphore;
        Signals[1].stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        SignalCount = 2u;
    }

    VkSemaphoreSubmitInfo WaitInfo{};
    WaitInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
    if (WaitSemaphore) {
        WaitInfo.semaphore = *WaitSemaphore;
        WaitInfo.stageMask = WaitStage;
    }

    VkSubmitInfo2 Submit{};
    Submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2;
    Submit.commandBufferInfoCount = CbCount;
    Submit.pCommandBufferInfos = Cbs;
    Submit.signalSemaphoreInfoCount = SignalCount;
    Submit.pSignalSemaphoreInfos = Signals;
    Submit.waitSemaphoreInfoCount = WaitSemaphore ? 1u : 0u;
    Submit.pWaitSemaphoreInfos = &WaitInfo;

    Detail::DrainUploadFlushes(GetDevice());
    VkResult Res = VK_SUCCESS;
    {
        std::lock_guard QueueLock(Detail::GetDeviceState().QueueMutex);
        Res = vkQueueSubmit2(GetQueue(), 1u, &Submit, VK_NULL_HANDLE);
    }
    if (Res != VK_SUCCESS)
        Utils::TraceLog(Utils::LogLevel::Fatal, "vk", "vkQueueSubmit2 failed (%d)", static_cast<int>(Res));

    S.PendingCommands.push_back({S.Current, Serial});
    S.Current = VK_NULL_HANDLE;
    S.Recorded = false;
    ++S.Submissions;
    Detail::MarkActiveUploadChunkSerial(Serial);
    if (S.AfterSubmit) S.AfterSubmit(Serial);
    return Serial;
}

uint64_t SubmitCommands(bool Wait) {
    if (!IsDeviceReady()) return 0u;
    auto& S = Detail::GetSyncState();
    if (!HasRecordedCommands() && S.Current == VK_NULL_HANDLE) {
        if (Wait) WaitSerial(S.NextSerial - 1u);
        return S.NextSerial - 1u;
    }
    const uint64_t Serial = SubmitWithSemaphores(nullptr, 0u, nullptr);
    if (Wait)
        WaitSerial(Serial);
    else
        Detail::PollCompletedSubmissions();
    return Serial;
}

bool FinishCommands() {
    if (!IsDeviceReady()) return false;
    return WaitSerial(SubmitCommands(false));
}

uint64_t GetSubmissionCount() {
    return Detail::GetSyncState().Submissions;
}
void NoteGpuWrite() {
    Detail::GetSyncState().Dirty = true;
}
bool IsGpuDirty() {
    return Detail::GetSyncState().Dirty;
}

void FullBarrier() {
    LeaveActiveRendering();
    VkMemoryBarrier2 Barrier{};
    Barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
    Barrier.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    Barrier.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
    Barrier.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    Barrier.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
    VkDependencyInfo Dep{};
    Dep.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    Dep.memoryBarrierCount = 1u;
    Dep.pMemoryBarriers = &Barrier;
    vkCmdPipelineBarrier2(GetCommandBuffer(), &Dep);
    auto& S = Detail::GetSyncState();
    S.Dirty = false;
    ++S.Barriers;
}

void BarrierIfDirty() {
    if (Detail::GetSyncState().Dirty) FullBarrier();
}

uint64_t GetBarrierCount() {
    return Detail::GetSyncState().Barriers;
}

} // namespace SplatPortEngine::Renderer::Vulkan
