#include "Mods/ModHookState.hpp"
#include "Mods/ModNativeState.hpp"
#include "ModRenderBridge.hpp"
#include "Mods/ModLoader.hpp"
#include "Gx2/RenderApi.hpp"
#include "Ui/ImGuiOverlay.hpp"
#include "Utils.hpp"
#include <algorithm>

#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace SplatPortEngine::Runtime::Mods {

namespace Detail {
std::atomic<bool> HasVpadHooksFlag{false};
std::atomic<bool> HasKpadProvidersFlag{false};
std::atomic<bool> HasAudioTapsFlag{false};
std::atomic<bool> HasFrameCaptureFlag{false};
std::atomic<bool> HasFrameSwapHooksFlag{false};
std::atomic<bool> HasSdlEventHooksFlag{false};
std::atomic<bool> DualViewFlag{false};
std::atomic<bool> SuppressCinemaHudFlag{false};
std::atomic<bool> RelativeMouseGamepadFlag{false};
std::atomic<bool> HasWindowTitleOverrideFlag{false};
} // namespace Detail

namespace ModDetail {

std::mutex& ExtMutex() {
    static std::mutex M;
    return M;
}
std::vector<ExtensionEntry>& VpadEntries() {
    static std::vector<ExtensionEntry> V;
    return V;
}
std::vector<ExtensionEntry>& KpadEntries() {
    static std::vector<ExtensionEntry> V;
    return V;
}
std::vector<ExtensionEntry>& AudioEntries() {
    static std::vector<ExtensionEntry> V;
    return V;
}
std::vector<ExtensionEntry>& FrameSwapEntries() {
    static std::vector<ExtensionEntry> V;
    return V;
}
std::vector<ExtensionEntry>& SdlEventEntries() {
    static std::vector<ExtensionEntry> V;
    return V;
}
ExtensionEntry& CaptureEntry() {
    static ExtensionEntry C;
    return C;
}
std::string& WindowTitleOverride() {
    static std::string S;
    return S;
}
std::atomic<bool>& RelativeMouseChangedFlag() {
    static std::atomic<bool> F{false};
    return F;
}
std::atomic<bool>& WindowTitleChangedFlag() {
    static std::atomic<bool> F{false};
    return F;
}
std::atomic<bool>& ScreenModeRequestedFlag() {
    static std::atomic<bool> F{false};
    return F;
}
std::atomic<int>& RequestedScreenModeVal() {
    static std::atomic<int> V{SPLATMOD_SCREEN_TV};
    return V;
}
std::atomic<int>& CurrentScreenModeAtomic() {
    static std::atomic<int> V{SPLATMOD_SCREEN_TV};
    return V;
}
std::atomic<bool>& QuitRequestedFlag() {
    static std::atomic<bool> F{false};
    return F;
}
std::atomic<uint64_t>& OpenMenuPageReq() {
    static std::atomic<uint64_t> Req{0};
    return Req;
}
std::atomic<bool>& CloseMenuReq() {
    static std::atomic<bool> Req{false};
    return Req;
}
std::vector<std::pair<uint64_t, std::string>>& RenderHooks() {
    static std::vector<std::pair<uint64_t, std::string>> Hooks;
    return Hooks;
}
std::unordered_map<std::string, uint32_t>& RenderHooksPendingGpu() {
    static std::unordered_map<std::string, uint32_t> Pending;
    return Pending;
}

static void DecrementPendingGpuLocked(const std::string& Owner) {
    auto It = RenderHooksPendingGpu().find(Owner);
    if (It != RenderHooksPendingGpu().end() && --It->second == 0u) RenderHooksPendingGpu().erase(It);
}

static void ScheduleRenderHookGpuDrain(const std::string& Owner) {
    if (Owner.empty()) return;
    if (!Renderer::ModRenderBridge::DeferAfterCurrentGpuWork([Owner]() {
            std::lock_guard Lock(ExtMutex());
            DecrementPendingGpuLocked(Owner);
        })) {
        std::lock_guard Lock(ExtMutex());
        DecrementPendingGpuLocked(Owner);
    }
}

void UnregisterRenderHooksForOwner(const std::string& Owner) {
    if (Owner.empty()) {
        Renderer::ModRenderBridge::Clear();
        std::lock_guard Lock(ExtMutex());
        RenderHooks().clear();
        return;
    }
    std::vector<uint64_t> Handles;
    {
        std::lock_guard Lock(ExtMutex());
        std::erase_if(RenderHooks(), [&Owner, &Handles](const auto& Entry) {
            if (Entry.second == Owner) {
                Handles.push_back(Entry.first);
                return true;
            }
            return false;
        });
        if (!Handles.empty()) RenderHooksPendingGpu()[Owner] += static_cast<uint32_t>(Handles.size());
    }
    for (uint64_t H : Handles) {
        Renderer::ModRenderBridge::UnregisterCallbacks(H);
        ScheduleRenderHookGpuDrain(Owner);
    }
}

static void InvokeInModOwnerScope(const char* Owner, void (*Body)(void*), void* BodyCtx) {
    if (!Body) return;
    ActiveModScope Scope(Owner ? Owner : "");
    Body(BodyCtx);
}

void EnsureOwnerScopeInvokerRegistered() {
    static std::once_flag Once;
    std::call_once(Once, []() { Renderer::ModRenderBridge::SetOwnerScopeInvoker(&InvokeInModOwnerScope); });
}

static void SyncExtFlagsLocked() {
    Detail::HasVpadHooksFlag.store(!VpadEntries().empty(), std::memory_order_relaxed);
    Detail::HasKpadProvidersFlag.store(!KpadEntries().empty(), std::memory_order_relaxed);
    Detail::HasAudioTapsFlag.store(!AudioEntries().empty(), std::memory_order_relaxed);
    Detail::HasFrameCaptureFlag.store(CaptureEntry().Handle != 0, std::memory_order_relaxed);
    Detail::HasFrameSwapHooksFlag.store(!FrameSwapEntries().empty(), std::memory_order_relaxed);
    Detail::HasSdlEventHooksFlag.store(!SdlEventEntries().empty(), std::memory_order_relaxed);
}

SplatModHookHandle ApiSetMenuPage(const char* Title, SplatModMenuPageCallback Draw, void* User) {
    if (!Title || !*Title || !Draw) return 0;
    const std::string Owner = ActiveModId();
    uint64_t ReplacedHandle = 0;
    {
        std::lock_guard Lock(ModMutex());
        LoadedMod* Target = nullptr;
        for (auto& M : LoadedMods()) {
            if (M.Id == Owner) {
                Target = &M;
                break;
            }
        }
        if (!Target) {
            Utils::TraceLog(Utils::LogLevel::Warning, "mods", "Cannot set menu page '%s' for unknown mod '%s'", Title,
                            Owner.c_str());
            return 0;
        }
        if (Target->MenuPage.Handle != 0u) {
            ReplacedHandle = Target->MenuPage.Handle;
            Target->MenuPage = {};
        }
    }
    if (ReplacedHandle != 0u) Renderer::Ui::UnregisterMenuPage(ReplacedHandle);

    EnsureOwnerScopeInvokerRegistered();
    const SplatModHookHandle UiHandle = Renderer::Ui::RegisterMenuPage(Title, Draw, User, Owner.c_str());
    const uint64_t Handle = UiHandle ? UiHandle : AllocateHandle();
    bool Stored = false;
    {
        std::lock_guard Lock(ModMutex());
        for (auto& M : LoadedMods()) {
            if (M.Id == Owner && M.MenuPage.Handle == 0u) {
                M.MenuPage = ModMenuPageView{Handle, Owner, Title, Draw, User};
                Stored = true;
                break;
            }
        }
    }
    if (!Stored) {
        if (UiHandle != 0u) Renderer::Ui::UnregisterMenuPage(UiHandle);
        return 0;
    }
    return Handle;
}

SplatModHookHandle ApiAddVpadHook(SplatModVpadCallback Cb, void* User) {
    if (!Cb) return 0;
    std::lock_guard Lock(ExtMutex());
    const uint64_t H = AllocateHandle();
    VpadEntries().push_back({H, reinterpret_cast<void*>(Cb), nullptr, User, ActiveModId()});
    SyncExtFlagsLocked();
    return H;
}

SplatModHookHandle ApiAddKpadProvider(SplatModKpadProvider Provider, void* User) {
    if (!Provider) return 0;
    std::lock_guard Lock(ExtMutex());
    const uint64_t H = AllocateHandle();
    KpadEntries().push_back({H, reinterpret_cast<void*>(Provider), nullptr, User, ActiveModId()});
    SyncExtFlagsLocked();
    return H;
}

SplatModHookHandle ApiAddAudioTap(SplatModAudioCallback Cb, void* User) {
    if (!Cb) return 0;
    std::lock_guard Lock(ExtMutex());
    const uint64_t H = AllocateHandle();
    AudioEntries().push_back({H, reinterpret_cast<void*>(Cb), nullptr, User, ActiveModId()});
    SyncExtFlagsLocked();
    return H;
}

SplatModHookHandle ApiSetFrameCapture(SplatModCaptureQuery Query, SplatModCaptureSubmit Submit, void* User) {
    std::lock_guard Lock(ExtMutex());
    if (!Query || !Submit) {
        CaptureEntry() = {};
        SyncExtFlagsLocked();
        return 0;
    }
    const uint64_t H = AllocateHandle();
    CaptureEntry() = {H, reinterpret_cast<void*>(Query), reinterpret_cast<void*>(Submit), User, ActiveModId()};
    SyncExtFlagsLocked();
    return H;
}

SplatModHookHandle ApiAddFrameSwapHook(SplatModFrameSwapCallback Cb, void* User) {
    if (!Cb) return 0;
    std::lock_guard Lock(ExtMutex());
    const uint64_t H = AllocateHandle();
    FrameSwapEntries().push_back({H, reinterpret_cast<void*>(Cb), nullptr, User, ActiveModId()});
    SyncExtFlagsLocked();
    return H;
}

SplatModHookHandle ApiAddSdlEventHook(SplatModSdlEventCallback Cb, void* User) {
    if (!Cb) return 0;
    std::lock_guard Lock(ExtMutex());
    const uint64_t H = AllocateHandle();
    SdlEventEntries().push_back({H, reinterpret_cast<void*>(Cb), nullptr, User, ActiveModId()});
    SyncExtFlagsLocked();
    return H;
}

bool ApiUnhookExtension(SplatModHookHandle Handle) {
    if (!Handle) return false;
    constexpr uint64_t kRenderHandleTag = 1ull << 63;
    if ((Handle & kRenderHandleTag) != 0u) {
        std::string Owner;
        {
            std::lock_guard Lock(ExtMutex());
            auto It = std::find_if(RenderHooks().begin(), RenderHooks().end(),
                                   [Handle](const auto& Entry) { return Entry.first == Handle; });
            if (It == RenderHooks().end()) return false;
            const std::string& Caller = ActiveModId();
            if (!It->second.empty() && Caller != It->second) return false;
            Owner = std::move(It->second);
            RenderHooks().erase(It);
            if (!Owner.empty()) ++RenderHooksPendingGpu()[Owner];
        }
        Renderer::ModRenderBridge::UnregisterCallbacks(Handle);
        ScheduleRenderHookGpuDrain(Owner);
        return true;
    }
    Renderer::Ui::UnregisterMenuPage(Handle);
    bool Removed = false;
    {
        std::lock_guard Lock(ModMutex());
        for (auto& M : LoadedMods()) {
            if (M.MenuPage.Handle == Handle) {
                M.MenuPage = {};
                Removed = true;
                break;
            }
        }
    }
    std::lock_guard Lock(ExtMutex());
    auto Erase = [Handle](auto& Vec) {
        const size_t Old = Vec.size();
        std::erase_if(Vec, [Handle](const auto& E) { return E.Handle == Handle; });
        return Vec.size() != Old;
    };
    Removed = Removed | Erase(VpadEntries()) | Erase(KpadEntries()) | Erase(AudioEntries()) |
              Erase(FrameSwapEntries()) | Erase(SdlEventEntries());
    if (CaptureEntry().Handle == Handle) {
        CaptureEntry() = {};
        Removed = true;
    }
    if (Removed) SyncExtFlagsLocked();
    return Removed;
}

void ResetAllExtensions() {
    Renderer::ModRenderBridge::Clear();
    std::vector<uint64_t> RemovedPages;
    {
        std::lock_guard Lock(ModMutex());
        for (auto& M : LoadedMods()) {
            if (M.MenuPage.Handle != 0u) {
                RemovedPages.push_back(M.MenuPage.Handle);
                M.MenuPage = {};
            }
        }
    }
    {
        std::lock_guard Lock(ExtMutex());
        VpadEntries().clear();
        KpadEntries().clear();
        AudioEntries().clear();
        FrameSwapEntries().clear();
        SdlEventEntries().clear();
        CaptureEntry() = {};
        RenderHooks().clear();
        RenderHooksPendingGpu().clear();
        WindowTitleOverride().clear();
        SyncExtFlagsLocked();
        Detail::HasWindowTitleOverrideFlag.store(false, std::memory_order_release);
    }
    for (uint64_t H : RemovedPages) Renderer::Ui::UnregisterMenuPage(H);
    Detail::DualViewFlag.store(false, std::memory_order_relaxed);
    Detail::SuppressCinemaHudFlag.store(false, std::memory_order_relaxed);
    Detail::RelativeMouseGamepadFlag.store(false, std::memory_order_relaxed);
    RelativeMouseChangedFlag().store(false, std::memory_order_relaxed);
    WindowTitleChangedFlag().store(false, std::memory_order_relaxed);
    ScreenModeRequestedFlag().store(false, std::memory_order_relaxed);
    QuitRequestedFlag().store(false, std::memory_order_relaxed);
    OpenMenuPageReq().store(0, std::memory_order_relaxed);
    CloseMenuReq().store(false, std::memory_order_relaxed);
}

bool ResetExtensionsByOwner(const std::string& ModId) {
    if (ModId.empty()) return false;
    uint64_t RemovedPage = 0;
    std::vector<uint64_t> RenderHandles;
    bool HasPendingGpu = false;
    {
        std::lock_guard Lock(ModMutex());
        for (auto& M : LoadedMods()) {
            if (M.Id == ModId && M.MenuPage.Handle != 0u) {
                RemovedPage = M.MenuPage.Handle;
                M.MenuPage = {};
                break;
            }
        }
    }
    {
        std::lock_guard Lock(ExtMutex());
        auto EraseByOwner = [&ModId](auto& Vec) {
            std::erase_if(Vec, [&ModId](const auto& E) { return E.OwnerModId == ModId; });
        };
        EraseByOwner(VpadEntries());
        EraseByOwner(KpadEntries());
        EraseByOwner(AudioEntries());
        EraseByOwner(FrameSwapEntries());
        EraseByOwner(SdlEventEntries());
        if (CaptureEntry().OwnerModId == ModId) CaptureEntry() = {};
        std::erase_if(RenderHooks(), [&ModId, &RenderHandles](const auto& Entry) {
            if (Entry.second == ModId) {
                RenderHandles.push_back(Entry.first);
                return true;
            }
            return false;
        });
        HasPendingGpu = RenderHooksPendingGpu().contains(ModId);
        SyncExtFlagsLocked();
    }
    if (RemovedPage != 0) {
        Renderer::Ui::UnregisterMenuPage(RemovedPage);
        uint64_t Expected = RemovedPage;
        OpenMenuPageReq().compare_exchange_strong(Expected, 0, std::memory_order_acq_rel);
    }
    for (uint64_t H : RenderHandles) Renderer::ModRenderBridge::UnregisterCallbacks(H);
    return !RenderHandles.empty() || HasPendingGpu;
}

} // namespace ModDetail
} // namespace SplatPortEngine::Runtime::Mods
