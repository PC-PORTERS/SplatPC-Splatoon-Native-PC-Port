#include "Backends/Vulkan/VkGpuProfile.hpp"
#include "Backends/Vulkan/VkInternal.hpp"
#include "Utils.hpp"

#include <algorithm>

namespace SplatPortEngine::Renderer::Vulkan {

namespace Detail {

SyncState& GetSyncState() {
    static SyncState State;
    return State;
}

void InitSyncObjects(VkDevice Device, uint32_t QueueFamily) {
    auto& S = GetSyncState();
    VkSemaphoreTypeCreateInfo TypeInfo{};
    TypeInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO;
    TypeInfo.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
    VkSemaphoreCreateInfo SemInfo{};
    SemInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    SemInfo.pNext = &TypeInfo;
    vkCreateSemaphore(Device, &SemInfo, nullptr, &S.Timeline);

    VkCommandPoolCreateInfo PoolInfo{};
    PoolInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    PoolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    PoolInfo.queueFamilyIndex = QueueFamily;
    vkCreateCommandPool(Device, &PoolInfo, nullptr, &S.CommandPool);
}

void ShutdownSyncObjects(VkDevice Device) {
    auto& S = GetSyncState();
    while (!S.Deferred.empty()) {
        S.Deferred.front().Fn();
        S.Deferred.pop_front();
    }
    ShutdownGpuProfile(Device);
    if (S.CommandPool != VK_NULL_HANDLE) vkDestroyCommandPool(Device, S.CommandPool, nullptr);
    S.CommandPool = VK_NULL_HANDLE;
    S.FreeCommands.clear();
    S.PendingCommands.clear();
    S.Current = VK_NULL_HANDLE;
    S.Prologue = VK_NULL_HANDLE;
    if (S.Timeline != VK_NULL_HANDLE) vkDestroySemaphore(Device, S.Timeline, nullptr);
    S.Timeline = VK_NULL_HANDLE;
    S.NextSerial = 1u;
    S.Completed = 0u;
    S.Recorded = false;
    S.Dirty = false;
    S.DirtyStage = 0;
    S.DirtyAccess = 0;
    S.BeforeEnd = nullptr;
    S.AfterSubmit = nullptr;
    S.LeaveRendering = nullptr;
}

void PollCompletedSubmissions() {
    auto& S = GetSyncState();
    if (S.Timeline == VK_NULL_HANDLE) return;
    uint64_t Value = 0u;
    if (S.Completed < S.NextSerial - 1u && vkGetSemaphoreCounterValue(GetDevice(), S.Timeline, &Value) == VK_SUCCESS) {
        S.Completed = std::max(S.Completed, Value);
    }
    while (!S.Deferred.empty() && S.Deferred.front().Serial <= S.Completed) {
        auto Fn = std::move(S.Deferred.front().Fn);
        S.Deferred.pop_front();
        Fn();
    }
    for (size_t I = 0u; I < S.PendingCommands.size();) {
        if (S.PendingCommands[I].Serial <= S.Completed) {
            S.FreeCommands.push_back(S.PendingCommands[I]);
            S.PendingCommands[I] = S.PendingCommands.back();
            S.PendingCommands.pop_back();
        } else {
            ++I;
        }
    }
    HarvestGpuProfile(S.Completed);
}

VkCommandBuffer BeginCommandBufferInternal() {
    PollCompletedSubmissions();
    auto& S = GetSyncState();
    const VkDevice Device = GetDevice();
    VkCommandBuffer Cb = VK_NULL_HANDLE;
    if (!S.FreeCommands.empty()) {
        Cb = S.FreeCommands.front().Cb;
        S.FreeCommands.pop_front();
        vkResetCommandBuffer(Cb, 0u);
    } else {
        VkCommandBufferAllocateInfo Info{};
        Info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        Info.commandPool = S.CommandPool;
        Info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        Info.commandBufferCount = 1u;
        vkAllocateCommandBuffers(Device, &Info, &Cb);
    }
    VkCommandBufferBeginInfo Begin{};
    Begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    Begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(Cb, &Begin);
    return Cb;
}

} // namespace Detail

CommandBatchScope::CommandBatchScope() : Active(BeginCommandBatch()) {}
CommandBatchScope::~CommandBatchScope() {
    if (Active) EndCommandBatch();
}

bool BeginCommandBatch() {
    return false;
}
void EndCommandBatch() {}

uint64_t GetRecordingSerial() {
    return Detail::GetSyncState().NextSerial;
}
uint64_t GetCompletedSerial() {
    Detail::PollCompletedSubmissions();
    return Detail::GetSyncState().Completed;
}
uint64_t GetKnownCompletedSerial() {
    return Detail::GetSyncState().Completed;
}

bool WaitSerial(uint64_t Serial, uint64_t TimeoutNs) {
    auto& S = Detail::GetSyncState();
    if (Serial >= S.NextSerial) SubmitCommands(false);
    if (Serial <= S.Completed) {
        Detail::PollCompletedSubmissions();
        return true;
    }
    VkSemaphoreWaitInfo Info{};
    Info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO;
    Info.semaphoreCount = 1u;
    Info.pSemaphores = &S.Timeline;
    Info.pValues = &Serial;
    const VkResult Res = vkWaitSemaphores(GetDevice(), &Info, TimeoutNs);
    Detail::PollCompletedSubmissions();
    if (Res == VK_ERROR_DEVICE_LOST) {
        Utils::TraceLog(Utils::LogLevel::Fatal, "vk", "Device lost waiting for submission %llu",
                        static_cast<unsigned long long>(Serial));
    }
    return Res == VK_SUCCESS;
}

void DeferCleanup(std::function<void()> Fn) {
    auto& S = Detail::GetSyncState();
    S.Deferred.push_back({S.NextSerial, std::move(Fn)});
}

namespace Detail {
static std::mutex& QueuedDeferMutex() {
    static std::mutex M;
    return M;
}
static std::vector<std::function<void()>>& QueuedDefers() {
    static std::vector<std::function<void()>> V;
    return V;
}
} // namespace Detail

void QueueDeferredCleanup(std::function<void()> Fn) {
    if (!Fn) return;
    std::lock_guard Lock(Detail::QueuedDeferMutex());
    Detail::QueuedDefers().push_back(std::move(Fn));
}

void FlushQueuedDeferredCleanups() {
    std::vector<std::function<void()>> Pending;
    {
        std::lock_guard Lock(Detail::QueuedDeferMutex());
        if (Detail::QueuedDefers().empty()) return;
        Pending = std::move(Detail::QueuedDefers());
        Detail::QueuedDefers().clear();
    }
    for (auto& Fn : Pending) DeferCleanup(std::move(Fn));
}

void DrainDeferredCleanups() {
    auto& S = Detail::GetSyncState();
    while (!S.Deferred.empty()) {
        auto Fn = std::move(S.Deferred.front().Fn);
        S.Deferred.pop_front();
        if (Fn) Fn();
    }
}

void RetainUntilCurrentSubmission(uint64_t SinceSerial) {
    auto& S = Detail::GetSyncState();
    Detail::RetainUploadChunksSince(SinceSerial);
    for (auto& Entry : S.Deferred) {
        if (Entry.Serial >= SinceSerial) Entry.Serial = std::max(Entry.Serial, S.NextSerial);
    }
}

VkCommandBuffer GetCommandBuffer() {
    auto& S = Detail::GetSyncState();
    if (S.Current == VK_NULL_HANDLE) {
        S.Current = Detail::BeginCommandBufferInternal();
        Detail::NoteGpuSubmitBegin(S.Current);
    }
    S.Recorded = true;
    return S.Current;
}

VkCommandBuffer GetPrologueCommandBuffer() {
    auto& S = Detail::GetSyncState();
    if (S.Prologue == VK_NULL_HANDLE) S.Prologue = Detail::BeginCommandBufferInternal();
    return S.Prologue;
}

bool HasRecordedCommands() {
    const auto& S = Detail::GetSyncState();
    return (S.Current != VK_NULL_HANDLE && S.Recorded) || S.Prologue != VK_NULL_HANDLE;
}

} // namespace SplatPortEngine::Renderer::Vulkan
