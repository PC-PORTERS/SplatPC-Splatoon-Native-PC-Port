#include "Runtime/Gx2/AsyncContextDetail.hpp"

namespace SplatPortEngine::Renderer::Gx2 {

namespace AsyncDetail {

struct FlushWork final : AsyncWork {
    void Run() override {
        if (FlushHook) FlushHook();
        if (PollQueriesHook) PollQueriesHook();
    }
};

} // namespace AsyncDetail

void SetAsyncWindow(void* Window) {
    AsyncDetail::AsyncWindow = Window;
}
void* GetAsyncWindow() {
    return AsyncDetail::AsyncWindow;
}
void SetCoreSlotHook(CoreSlotHookFn Hook) {
    AsyncDetail::CoreSlotHook = Hook;
}

void SetRenderSyncHooks(void (*FlushFn)(), bool (*FinishFn)(), void (*PollQueriesFn)(),
                        void (*ServiceQueryWaiterFn)()) {
    AsyncDetail::FlushHook = FlushFn;
    AsyncDetail::FinishHook = FinishFn;
    AsyncDetail::PollQueriesHook = PollQueriesFn;
    AsyncDetail::ServiceQueryWaiterHook = ServiceQueryWaiterFn;
}

bool IsRenderThreadRunning() {
    return AsyncDetail::ThreadRunning.load(std::memory_order_acquire);
}
void EnterRenderLock() {
    AsyncDetail::RenderMutex.lock();
}
void LeaveRenderLock() {
    AsyncDetail::RenderMutex.unlock();
}

bool IsAsyncQueueActive() {
    return IsRenderThreadRunning();
}
bool IsAsyncQueueIdle() {
    std::lock_guard Lock(AsyncDetail::QueueMutex);
    return AsyncDetail::Queue.empty() && !AsyncDetail::Executing.load(std::memory_order_acquire);
}

void SetQueryWaiterCount(bool Waiting) {
    if (Waiting) {
        AsyncDetail::QueryWaiters.fetch_add(1, std::memory_order_release);
        AsyncDetail::QueueCv.notify_one();
    } else {
        AsyncDetail::QueryWaiters.fetch_sub(1, std::memory_order_release);
    }
}

void FlushGpuAsync() {
    AsyncDetail::FlushCount.fetch_add(1, std::memory_order_relaxed);
    if (IsAsyncQueueActive()) {
        PostAsyncWork(std::make_unique<AsyncDetail::FlushWork>());
        return;
    }
    RunOnRenderThread(true, [] {
        if (AsyncDetail::FlushHook) AsyncDetail::FlushHook();
        if (AsyncDetail::PollQueriesHook) AsyncDetail::PollQueriesHook();
    });
}

bool FinishGpuSync() {
    AsyncDetail::FinishCount.fetch_add(1, std::memory_order_relaxed);
    bool Ok = false;
    RunOnRenderThread(true, [&] {
        if (AsyncDetail::FinishHook) Ok = AsyncDetail::FinishHook();
        if (AsyncDetail::PollQueriesHook) AsyncDetail::PollQueriesHook();
    });
    return Ok;
}

uint64_t GetGpuFlushCount() {
    return AsyncDetail::FlushCount.load(std::memory_order_relaxed);
}
uint64_t GetGpuFinishCount() {
    return AsyncDetail::FinishCount.load(std::memory_order_relaxed);
}

} // namespace SplatPortEngine::Renderer::Gx2
