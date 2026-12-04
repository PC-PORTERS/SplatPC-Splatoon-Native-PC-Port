#include "ModRenderBridge.hpp"

#include <atomic>
#include <mutex>

namespace SplatPortEngine::Renderer {

namespace Detail {

std::mutex BridgeMutex;
std::atomic<uint64_t> NextHandle{1};
uint64_t ActiveHandle{0};
SplatModRenderCallbacks ActiveCallbacks{};
void* ActiveUser{nullptr};
bool HasCallbacks{false};
std::atomic<bool> HasCallbacksAtomic{false};

} // namespace Detail

SplatModHookHandle ModRenderBridge::RegisterCallbacks(const SplatModRenderCallbacks& Callbacks, void* User) {
    std::lock_guard Lock(Detail::BridgeMutex);
    const uint64_t Handle = Detail::NextHandle.fetch_add(1u, std::memory_order_relaxed);
    Detail::ActiveHandle = Handle;
    Detail::ActiveCallbacks = Callbacks;
    Detail::ActiveUser = User;
    Detail::HasCallbacks = true;
    Detail::HasCallbacksAtomic.store(true, std::memory_order_release);
    return Handle;
}

bool ModRenderBridge::UnregisterCallbacks(SplatModHookHandle Handle) {
    std::lock_guard Lock(Detail::BridgeMutex);
    if (!Detail::HasCallbacks || Detail::ActiveHandle != Handle) return false;
    Detail::ActiveHandle = 0;
    Detail::ActiveCallbacks = {};
    Detail::ActiveUser = nullptr;
    Detail::HasCallbacks = false;
    Detail::HasCallbacksAtomic.store(false, std::memory_order_release);
    return true;
}

void ModRenderBridge::Clear() {
    std::lock_guard Lock(Detail::BridgeMutex);
    Detail::ActiveHandle = 0;
    Detail::ActiveCallbacks = {};
    Detail::ActiveUser = nullptr;
    Detail::HasCallbacks = false;
    Detail::HasCallbacksAtomic.store(false, std::memory_order_release);
}

bool ModRenderBridge::HasActiveCallbacks() {
    return Detail::HasCallbacksAtomic.load(std::memory_order_acquire);
}

void ModRenderBridge::NotifyInit(const SplatModVulkanContext& Context) {
    SplatModRenderCallbacks Callbacks{};
    void* User{nullptr};
    {
        std::lock_guard Lock(Detail::BridgeMutex);
        if (!Detail::HasCallbacks || !Detail::ActiveCallbacks.on_init) return;
        Callbacks = Detail::ActiveCallbacks;
        User = Detail::ActiveUser;
    }
    Callbacks.on_init(&Context, User);
}

bool ModRenderBridge::NotifyPreDraw(const SplatModDrawInfo& DrawInfo) {
    if (!Detail::HasCallbacksAtomic.load(std::memory_order_acquire)) return false;
    SplatModRenderCallbacks Callbacks{};
    void* User{nullptr};
    {
        std::lock_guard Lock(Detail::BridgeMutex);
        if (!Detail::HasCallbacks || !Detail::ActiveCallbacks.on_pre_draw) return false;
        Callbacks = Detail::ActiveCallbacks;
        User = Detail::ActiveUser;
    }
    return Callbacks.on_pre_draw(&DrawInfo, User);
}

void ModRenderBridge::NotifyPostDraw(const SplatModDrawInfo& DrawInfo) {
    if (!Detail::HasCallbacksAtomic.load(std::memory_order_acquire)) return;
    SplatModRenderCallbacks Callbacks{};
    void* User{nullptr};
    {
        std::lock_guard Lock(Detail::BridgeMutex);
        if (!Detail::HasCallbacks || !Detail::ActiveCallbacks.on_post_draw) return;
        Callbacks = Detail::ActiveCallbacks;
        User = Detail::ActiveUser;
    }
    Callbacks.on_post_draw(&DrawInfo, User);
}

void ModRenderBridge::NotifyPostProcess(const SplatModPostProcessInfo& Info) {
    SplatModRenderCallbacks Callbacks{};
    void* User{nullptr};
    {
        std::lock_guard Lock(Detail::BridgeMutex);
        if (!Detail::HasCallbacks || !Detail::ActiveCallbacks.on_post_process) return;
        Callbacks = Detail::ActiveCallbacks;
        User = Detail::ActiveUser;
    }
    Callbacks.on_post_process(&Info, User);
}

void ModRenderBridge::NotifyShutdown() {
    SplatModRenderCallbacks Callbacks{};
    void* User{nullptr};
    {
        std::lock_guard Lock(Detail::BridgeMutex);
        if (!Detail::HasCallbacks || !Detail::ActiveCallbacks.on_shutdown) return;
        Callbacks = Detail::ActiveCallbacks;
        User = Detail::ActiveUser;
    }
    Callbacks.on_shutdown(User);
}

} // namespace SplatPortEngine::Renderer
