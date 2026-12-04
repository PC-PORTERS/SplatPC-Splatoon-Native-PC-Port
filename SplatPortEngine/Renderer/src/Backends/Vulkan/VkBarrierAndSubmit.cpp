#include "Backends/Vulkan/VkGpuProfile.hpp"
#include "Backends/Vulkan/VkInternal.hpp"
#include "Backends/Vulkan/VkHazardTracker.hpp"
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
    const uint64_t Serial = S.NextSerial++;
    Detail::NoteGpuSubmitEnd(S.Current, Serial);
    vkEndCommandBuffer(S.Current);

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
void NoteGpuWrite(VkPipelineStageFlags2 Stage, VkAccessFlags2 Access) {
    auto& S = Detail::GetSyncState();
    S.Dirty = true;
    S.DirtyStage |= Stage;
    S.DirtyAccess |= Access;
}
bool IsGpuDirty() {
    return Detail::GetSyncState().Dirty;
}

void BarrierFor(VkPipelineStageFlags2 DstStage, VkAccessFlags2 DstAccess) {
    LeaveActiveRendering();
    auto& S = Detail::GetSyncState();
    VkPipelineStageFlags2 SrcStage = S.DirtyStage;
    VkAccessFlags2 SrcAccess = S.DirtyAccess;
    if (S.PrologueDirty) {
        SrcStage |= VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
        SrcAccess |= VK_ACCESS_2_TRANSFER_WRITE_BIT;
        S.PrologueDirty = false;
    }
    for (Image* Img : S.PendingWriteImages) {
        if (!Img) continue;
        SrcStage |= Img->PendingWriteStage;
        SrcAccess |= Img->PendingWriteAccess;
        Img->PendingWriteStage = 0u;
        Img->PendingWriteAccess = 0u;
        Img->SyncedReadStages = 0u;
        Img->SyncedReadAccess = 0u;
        Img->InPendingWriteList = false;
    }
    S.PendingWriteImages.clear();

    VkMemoryBarrier2 Barrier{};
    Barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
    Barrier.srcStageMask = SrcStage ? SrcStage
                                    : (VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT | VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT |
                                       VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
    Barrier.srcAccessMask = SrcAccess ? SrcAccess : VK_ACCESS_2_MEMORY_WRITE_BIT;
    Barrier.dstStageMask = DstStage;
    Barrier.dstAccessMask = DstAccess;
    VkDependencyInfo Dep{};
    Dep.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    Dep.memoryBarrierCount = 1u;
    Dep.pMemoryBarriers = &Barrier;
    vkCmdPipelineBarrier2(GetCommandBuffer(), &Dep);
    S.Dirty = false;
    S.DirtyStage = 0;
    S.DirtyAccess = 0;
    ++S.Barriers;
}

void FullBarrier() {
    BarrierFor(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
}

void BarrierIfDirtyFor(VkPipelineStageFlags2 DstStage, VkAccessFlags2 DstAccess) {
    auto& S = Detail::GetSyncState();
    if (S.Dirty) {
        BarrierFor(DstStage, DstAccess);
    } else if (!S.PendingWriteImages.empty() || S.PrologueDirty) {
        FlushAllPendingImageHazards(DstStage, DstAccess);
    }
}

void BarrierIfDirty() {
    auto& S = Detail::GetSyncState();
    constexpr VkPipelineStageFlags2 AllStage = VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT |
                                               VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT |
                                               VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
    constexpr VkAccessFlags2 AllAccess = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
    if (S.Dirty) {
        BarrierFor(AllStage, AllAccess);
    } else if (!S.PendingWriteImages.empty() || S.PrologueDirty) {
        FlushAllPendingImageHazards(AllStage, AllAccess);
    }
}

uint64_t GetBarrierCount() {
    return Detail::GetSyncState().Barriers;
}

} // namespace SplatPortEngine::Renderer::Vulkan
