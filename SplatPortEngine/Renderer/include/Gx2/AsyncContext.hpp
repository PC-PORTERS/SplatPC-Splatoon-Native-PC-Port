#pragma once

#include <cstdint>
#include <memory>
#include <type_traits>

namespace SplatPortEngine::Renderer::Gx2 {

class AsyncWork {
public:
    virtual ~AsyncWork() = default;
    virtual void Run() = 0;
    virtual bool Replayable() const { return true; }
};

using RenderTaskFn = void (*)(void* Context);
using CoreSlotHookFn = void (*)(void* CoreSlot);

void SetAsyncWindow(void* Window);
void* GetAsyncWindow();
void SetCoreSlotHook(CoreSlotHookFn Hook);
void SetRenderSyncHooks(void (*FlushFn)(), bool (*FinishFn)(), void (*PollQueriesFn)(), void (*ServiceQueryWaiterFn)());

void StartRenderThread();
void StopRenderThread();
bool IsRenderThreadRunning();

void EnterRenderLock();
void LeaveRenderLock();

class RenderLockScope {
public:
    RenderLockScope() { EnterRenderLock(); }
    ~RenderLockScope() { LeaveRenderLock(); }
    RenderLockScope(const RenderLockScope&) = delete;
    RenderLockScope& operator=(const RenderLockScope&) = delete;
};

void ExecuteOnRenderThread(bool Gpu, RenderTaskFn Task, void* Context, void* CoreSlot = nullptr);

template <class Fn> void RunOnRenderThread(bool Gpu, Fn&& Callback, void* CoreSlot = nullptr) {
    ExecuteOnRenderThread(
        Gpu, [](void* Ptr) { (*static_cast<std::remove_reference_t<Fn>*>(Ptr))(); }, &Callback, CoreSlot);
}

bool IsAsyncQueueActive();
bool IsAsyncQueueIdle();
void SetQueryWaiterCount(bool Waiting);
void PostAsyncWork(std::unique_ptr<AsyncWork> Work, void* CoreSlot = nullptr);

void FlushGpuAsync();
void DrainGpuAsync();
bool FinishGpuSync();
uint64_t GetGpuFlushCount();
uint64_t GetGpuFinishCount();

} // namespace SplatPortEngine::Renderer::Gx2
