#include "Gx2/AsyncContextDetail.hpp"
#include "Gx2/FrameInterp.hpp"
#include "Gx2/Perf.hpp"
#include "Gx2/WriteWatch.hpp"
#include "HostBridge.hpp"

#include <chrono>
#include <vector>

namespace SplatPortEngine::Renderer::Gx2 {

namespace AsyncDetail {

std::recursive_mutex RenderMutex;
std::mutex QueueMutex;
std::condition_variable QueueCv;
std::deque<QueueEntry> Queue;
bool StopRequested{false};
bool Started{false};
std::condition_variable StartedCv;
std::atomic<bool> ThreadRunning{false};
std::atomic<bool> Executing{false};
std::thread RenderThread;
std::thread::id RenderThreadId{};
std::atomic<int> QueryWaiters{0};
std::atomic<uint64_t> FlushCount{0};
std::atomic<uint64_t> FinishCount{0};

static void RecordRenderBusyNs(uint64_t BusyNs) {
    if (!IsPerfEnabled()) return;
    constexpr size_t Idx = static_cast<size_t>(PerfSlot::RenderBusy);
    PerfNs[Idx].fetch_add(BusyNs, std::memory_order_relaxed);
    PerfCalls[Idx].fetch_add(1u, std::memory_order_relaxed);
}

static uint64_t NowNs() {
    using Clock = std::chrono::steady_clock;
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now().time_since_epoch()).count());
}

static bool PopBatch(std::vector<QueueEntry>& Batch) {
    std::unique_lock Lock(QueueMutex);
    Executing.store(false, std::memory_order_release);
    while (Queue.empty() && !StopRequested) {
        if (QueryWaiters.load(std::memory_order_acquire) > 0 && ServiceQueryWaiterHook) {
            Lock.unlock();
            {
                std::lock_guard RenderLock(RenderMutex);
                ServiceQueryWaiterHook();
            }
            FrameInterp::Service();
            std::this_thread::yield();
            Lock.lock();
            continue;
        }
        const uint64_t Deadline = FrameInterp::DeadlineNs();
        if (Deadline == 0) {
            QueueCv.wait(Lock);
        } else {
            const uint64_t Now = NowNs();
            if (Deadline > 1 && Now < Deadline) QueueCv.wait_for(Lock, std::chrono::nanoseconds(Deadline - Now));
            Lock.unlock();
            FrameInterp::Service();
            Lock.lock();
        }
    }
    if (StopRequested && Queue.empty()) return false;
    Executing.store(true, std::memory_order_release);
    Batch.clear();
    Batch.reserve(Queue.size());
    for (QueueEntry& Entry : Queue) Batch.push_back(std::move(Entry));
    Queue.clear();
    return true;
}

static void RenderLoop() {
    {
        std::lock_guard Lock(QueueMutex);
        RenderThreadId = std::this_thread::get_id();
        Started = true;
    }
    StartedCv.notify_all();
    std::vector<QueueEntry> Batch;
    while (PopBatch(Batch)) {
        std::lock_guard RenderLock(RenderMutex);
        WriteWatchBeginBatch();
        const bool PerfOn = IsRenderBusyEnabled();
        const uint64_t BatchStart = PerfOn ? NowNs() : 0u;
        for (QueueEntry& Entry : Batch) {
            FrameInterp::BeforeQueueItem();
            if (CoreSlotHook && Entry.CoreSlot) CoreSlotHook(Entry.CoreSlot);
            if (Entry.Work) {
                Entry.Work->Run();
                FrameInterp::KeepWork(std::move(Entry.Work));
            } else if (Entry.Sync) {
                Entry.Sync->Fn(Entry.Sync->Context);
                std::lock_guard SyncLock(Entry.Sync->Mutex);
                Entry.Sync->Done = true;
                Entry.Sync->Cv.notify_all();
            }
            if (QueryWaiters.load(std::memory_order_acquire) > 0 && ServiceQueryWaiterHook) ServiceQueryWaiterHook();
        }
        if (PerfOn) {
            const uint64_t BusyNs = NowNs() - BatchStart;
            FrameInterp::AddBusyNs(BusyNs);
            RecordRenderBusyNs(BusyNs);
        }
        if (PollQueriesHook) PollQueriesHook();
        WriteWatchEndBatch();
    }
    ThreadRunning.store(false, std::memory_order_release);
}

} // namespace AsyncDetail

void StartRenderThread() {
    if (AsyncDetail::ThreadRunning.load(std::memory_order_acquire)) return;
    AsyncDetail::StopRequested = false;
    AsyncDetail::Started = false;
    AsyncDetail::ThreadRunning.store(true, std::memory_order_release);
    AsyncDetail::RenderThread = std::thread(AsyncDetail::RenderLoop);
    std::unique_lock Lock(AsyncDetail::QueueMutex);
    AsyncDetail::StartedCv.wait(Lock, [] { return AsyncDetail::Started; });
}

void StopRenderThread() {
    if (!AsyncDetail::RenderThread.joinable()) return;
    {
        std::lock_guard Lock(AsyncDetail::QueueMutex);
        AsyncDetail::StopRequested = true;
    }
    AsyncDetail::QueueCv.notify_all();
    AsyncDetail::RenderThread.join();
    AsyncDetail::ThreadRunning.store(false, std::memory_order_release);
}

void ExecuteOnRenderThread(bool Gpu, RenderTaskFn Task, void* Context, void* CoreSlot) {
    (void)Gpu;
    if (!IsRenderThreadRunning() || std::this_thread::get_id() == AsyncDetail::RenderThreadId) {
        RenderLockScope Scope;
        const uint64_t Start = IsRenderBusyEnabled() ? AsyncDetail::NowNs() : 0u;
        if (AsyncDetail::CoreSlotHook && CoreSlot) AsyncDetail::CoreSlotHook(CoreSlot);
        Task(Context);
        if (Start != 0u) AsyncDetail::RecordRenderBusyNs(AsyncDetail::NowNs() - Start);
        return;
    }

    AsyncDetail::SyncTask Sync{};
    Sync.Fn = Task;
    Sync.Context = Context;
    {
        std::lock_guard Lock(AsyncDetail::QueueMutex);
        AsyncDetail::Queue.push_back({nullptr, &Sync, CoreSlot});
    }
    AsyncDetail::QueueCv.notify_all();

    const auto& Host = GetHostCallbacks();
    const uint32_t SpinUs = Host.SpinBudgetUs ? Host.SpinBudgetUs(50, Host.User) : 50;
    const auto Deadline = std::chrono::steady_clock::now() + std::chrono::microseconds(SpinUs);
    std::unique_lock SyncLock(Sync.Mutex);
    while (!Sync.Done && std::chrono::steady_clock::now() < Deadline) {
        SyncLock.unlock();
        std::this_thread::yield();
        SyncLock.lock();
    }
    Sync.Cv.wait(SyncLock, [&] { return Sync.Done; });
}

void PostAsyncWork(std::unique_ptr<AsyncWork> Work, void* CoreSlot) {
    if (!Work) return;
    if (!IsRenderThreadRunning()) {
        RenderLockScope Scope;
        const uint64_t Start = IsRenderBusyEnabled() ? AsyncDetail::NowNs() : 0u;
        if (AsyncDetail::CoreSlotHook && CoreSlot) AsyncDetail::CoreSlotHook(CoreSlot);
        Work->Run();
        FrameInterp::KeepWork(std::move(Work));
        if (Start != 0u) AsyncDetail::RecordRenderBusyNs(AsyncDetail::NowNs() - Start);
        return;
    }
    bool WasEmpty = false;
    {
        std::lock_guard Lock(AsyncDetail::QueueMutex);
        WasEmpty = AsyncDetail::Queue.empty();
        AsyncDetail::Queue.push_back({std::move(Work), nullptr, CoreSlot});
    }
    if (WasEmpty) AsyncDetail::QueueCv.notify_one();
}

} // namespace SplatPortEngine::Renderer::Gx2
