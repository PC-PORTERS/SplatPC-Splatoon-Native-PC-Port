#include "ModRenderBridge.hpp"

#include <algorithm>
#include <atomic>
#include <mutex>
#include <random>
#include <vector>

namespace SplatPortEngine::Renderer {

namespace Detail {

struct RenderHookEntry {
    SplatModHookHandle Handle{0};
    SplatModRenderCallbacks Callbacks{};
    void* User{nullptr};
    std::string Owner;
};

constexpr uint64_t kRenderHandleTag = 1ull << 63;

std::mutex BridgeMutex;
std::vector<RenderHookEntry> Entries;
std::atomic<bool> HasCallbacksAtomic{false};
std::atomic<bool> HasPresentCallbacksAtomic{false};
bool HasInitContext{false};
SplatModVulkanContext LastContext{};
void (*DeferCleanupHook)(std::function<void()> Fn){nullptr};
std::atomic<ModRenderBridge::OwnerScopeInvoker> ScopeInvoker{nullptr};

static uint64_t NextRenderTokenLocked() {
    static uint64_t State = []() -> uint64_t {
        std::random_device Rd;
        const uint64_t Lo = static_cast<uint64_t>(Rd());
        const uint64_t Hi = static_cast<uint64_t>(Rd());
        uint64_t Seed = (Hi << 32) ^ Lo ^ 0x9E3779B97F4A7C15ull;
        return Seed ? Seed : 0xD1B54A32D192ED03ull;
    }();
    for (;;) {
        State += 0x9E3779B97F4A7C15ull;
        uint64_t Z = State;
        Z = (Z ^ (Z >> 30)) * 0xBF58476D1CE4E5B9ull;
        Z = (Z ^ (Z >> 27)) * 0x94D049BB133111EBull;
        Z = Z ^ (Z >> 31);
        const uint64_t Candidate = kRenderHandleTag | (Z & ~kRenderHandleTag);
        if ((Candidate & ~kRenderHandleTag) == 0u) continue;
        const bool Collision = std::any_of(Entries.begin(), Entries.end(),
                                           [Candidate](const RenderHookEntry& E) { return E.Handle == Candidate; });
        if (!Collision) return Candidate;
    }
}

static void SyncFlagsLocked() {
    HasCallbacksAtomic.store(!Entries.empty(), std::memory_order_release);
    const bool HasPresent = std::any_of(Entries.begin(), Entries.end(),
                                        [](const RenderHookEntry& E) { return E.Callbacks.on_present != nullptr; });
    HasPresentCallbacksAtomic.store(HasPresent, std::memory_order_release);
}

template <class Fn> static void RunInOwnerScope(const std::string& Owner, Fn&& Callback) {
    ModRenderBridge::InvokeInOwnerScope(
        Owner.c_str(), [](void* Ptr) { (*static_cast<std::remove_reference_t<Fn>*>(Ptr))(); }, &Callback);
}

} // namespace Detail

void ModRenderBridge::SetOwnerScopeInvoker(OwnerScopeInvoker Invoker) {
    Detail::ScopeInvoker.store(Invoker, std::memory_order_release);
}

void ModRenderBridge::InvokeInOwnerScope(const char* Owner, void (*Body)(void*), void* BodyCtx) {
    if (!Body) return;
    OwnerScopeInvoker Invoker = Detail::ScopeInvoker.load(std::memory_order_acquire);
    if (Invoker && Owner && *Owner) {
        Invoker(Owner, Body, BodyCtx);
    } else {
        Body(BodyCtx);
    }
}

SplatModHookHandle ModRenderBridge::RegisterCallbacks(const SplatModRenderCallbacks& Callbacks, void* User,
                                                      const std::string& Owner,
                                                      std::function<void(SplatModHookHandle)> OnRegistered) {
    SplatModHookHandle Handle = 0;
    bool CallInit = false;
    SplatModVulkanContext Ctx{};
    {
        std::lock_guard Lock(Detail::BridgeMutex);
        Handle = Detail::NextRenderTokenLocked();
        Detail::Entries.push_back({Handle, Callbacks, User, Owner});
        Detail::SyncFlagsLocked();
        if (Detail::HasInitContext && Callbacks.on_init) {
            CallInit = true;
            Ctx = Detail::LastContext;
        }
    }
    if (OnRegistered) OnRegistered(Handle);
    if (CallInit) Detail::RunInOwnerScope(Owner, [&]() { Callbacks.on_init(&Ctx, User); });
    return Handle;
}

bool ModRenderBridge::UnregisterCallbacks(SplatModHookHandle Handle) {
    if ((Handle & Detail::kRenderHandleTag) == 0u) return false;
    std::lock_guard Lock(Detail::BridgeMutex);
    const size_t OldSize = Detail::Entries.size();
    std::erase_if(Detail::Entries, [Handle](const Detail::RenderHookEntry& E) { return E.Handle == Handle; });
    if (Detail::Entries.size() == OldSize) return false;
    Detail::SyncFlagsLocked();
    return true;
}

void ModRenderBridge::Clear() {
    std::lock_guard Lock(Detail::BridgeMutex);
    Detail::Entries.clear();
    Detail::SyncFlagsLocked();
}

void ModRenderBridge::SetDeferCleanupHook(void (*Hook)(std::function<void()> Fn)) {
    std::lock_guard Lock(Detail::BridgeMutex);
    Detail::DeferCleanupHook = Hook;
}

bool ModRenderBridge::DeferAfterCurrentGpuWork(std::function<void()> Fn) {
    if (!Fn) return false;
    void (*Hook)(std::function<void()> Fn) = nullptr;
    {
        std::lock_guard Lock(Detail::BridgeMutex);
        Hook = Detail::DeferCleanupHook;
    }
    if (!Hook) return false;
    Hook(std::move(Fn));
    return true;
}

bool ModRenderBridge::HasActiveCallbacks() {
    return Detail::HasCallbacksAtomic.load(std::memory_order_acquire);
}

bool ModRenderBridge::HasPresentCallbacks() {
    return Detail::HasPresentCallbacksAtomic.load(std::memory_order_acquire);
}

void ModRenderBridge::NotifyInit(const SplatModVulkanContext& Context) {
    std::vector<Detail::RenderHookEntry> Snapshot;
    {
        std::lock_guard Lock(Detail::BridgeMutex);
        Detail::LastContext = Context;
        Detail::HasInitContext = true;
        Snapshot = Detail::Entries;
    }
    for (const auto& E : Snapshot) {
        if (E.Callbacks.on_init) Detail::RunInOwnerScope(E.Owner, [&]() { E.Callbacks.on_init(&Context, E.User); });
    }
}

bool ModRenderBridge::NotifyPreDraw(const SplatModDrawInfo& DrawInfo) {
    if (!Detail::HasCallbacksAtomic.load(std::memory_order_acquire)) return false;
    std::vector<Detail::RenderHookEntry> Snapshot;
    {
        std::lock_guard Lock(Detail::BridgeMutex);
        Snapshot = Detail::Entries;
    }
    for (const auto& E : Snapshot) {
        if (!E.Callbacks.on_pre_draw) continue;
        bool Skip = false;
        Detail::RunInOwnerScope(E.Owner, [&]() { Skip = E.Callbacks.on_pre_draw(&DrawInfo, E.User); });
        if (Skip) return true;
    }
    return false;
}

void ModRenderBridge::NotifyPostDraw(const SplatModDrawInfo& DrawInfo) {
    if (!Detail::HasCallbacksAtomic.load(std::memory_order_acquire)) return;
    std::vector<Detail::RenderHookEntry> Snapshot;
    {
        std::lock_guard Lock(Detail::BridgeMutex);
        Snapshot = Detail::Entries;
    }
    for (const auto& E : Snapshot) {
        if (E.Callbacks.on_post_draw)
            Detail::RunInOwnerScope(E.Owner, [&]() { E.Callbacks.on_post_draw(&DrawInfo, E.User); });
    }
}

void ModRenderBridge::NotifyPostProcess(const SplatModPostProcessInfo& Info) {
    if (!Detail::HasCallbacksAtomic.load(std::memory_order_acquire)) return;
    std::vector<Detail::RenderHookEntry> Snapshot;
    {
        std::lock_guard Lock(Detail::BridgeMutex);
        Snapshot = Detail::Entries;
    }
    for (const auto& E : Snapshot) {
        if (E.Callbacks.on_post_process)
            Detail::RunInOwnerScope(E.Owner, [&]() { E.Callbacks.on_post_process(&Info, E.User); });
    }
}

bool ModRenderBridge::NotifyPresent(const SplatModPresentInfo& Info, SplatModPresentOutput& Out) {
    if (!Detail::HasPresentCallbacksAtomic.load(std::memory_order_acquire)) return false;
    std::vector<Detail::RenderHookEntry> Snapshot;
    {
        std::lock_guard Lock(Detail::BridgeMutex);
        Snapshot = Detail::Entries;
    }
    SplatModPresentInfo Current = Info;
    bool Modified = false;
    for (const auto& E : Snapshot) {
        if (!E.Callbacks.on_present) continue;
        SplatModPresentOutput StepOut{};
        bool Ran = false;
        Detail::RunInOwnerScope(E.Owner, [&]() { Ran = E.Callbacks.on_present(&Current, &StepOut, E.User); });
        if (Ran && StepOut.image != nullptr && StepOut.width > 0u && StepOut.height > 0u) {
            Out = StepOut;
            Modified = true;
            Current.src_image = StepOut.image;
            Current.src_view = StepOut.view;
            Current.src_format = StepOut.format;
            Current.src_width = StepOut.width;
            Current.src_height = StepOut.height;
            Current.src_tex_width = StepOut.tex_width ? StepOut.tex_width : StepOut.width;
            Current.src_tex_height = StepOut.tex_height ? StepOut.tex_height : StepOut.height;
        }
    }
    return Modified;
}

void ModRenderBridge::NotifyShutdown() {
    std::vector<Detail::RenderHookEntry> Snapshot;
    {
        std::lock_guard Lock(Detail::BridgeMutex);
        Detail::HasInitContext = false;
        Snapshot = Detail::Entries;
    }
    for (const auto& E : Snapshot) {
        if (E.Callbacks.on_shutdown) Detail::RunInOwnerScope(E.Owner, [&]() { E.Callbacks.on_shutdown(E.User); });
    }
}

} // namespace SplatPortEngine::Renderer
