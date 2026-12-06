#include "Mods/ModHookState.hpp"
#include "Mods/ModNativeState.hpp"
#include "ModRenderBridge.hpp"
#include "Mods/ModLoader.hpp"
#include "Gx2/RenderApi.hpp"
#include "Ui/ImGuiOverlay.hpp"

#include <mutex>
#include <string>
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
std::vector<ModMenuPageView>& MenuPages() {
    static std::vector<ModMenuPageView> V;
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

static void SyncExtFlagsLocked() {
    Detail::HasVpadHooksFlag.store(!VpadEntries().empty(), std::memory_order_relaxed);
    Detail::HasKpadProvidersFlag.store(!KpadEntries().empty(), std::memory_order_relaxed);
    Detail::HasAudioTapsFlag.store(!AudioEntries().empty(), std::memory_order_relaxed);
    Detail::HasFrameCaptureFlag.store(CaptureEntry().Handle != 0, std::memory_order_relaxed);
    Detail::HasFrameSwapHooksFlag.store(!FrameSwapEntries().empty(), std::memory_order_relaxed);
    Detail::HasSdlEventHooksFlag.store(!SdlEventEntries().empty(), std::memory_order_relaxed);
}

SplatModHookHandle ApiAddMenuPage(const char* Title, SplatModMenuPageCallback Draw, SplatModMenuStatusCallback Status,
                                  void* User) {
    if (!Title || !*Title || !Draw) return 0;
    const SplatModHookHandle UiHandle = Renderer::Ui::RegisterMenuPage(Title, Draw, Status, User);
    const uint64_t Handle = UiHandle ? UiHandle : AllocateHandle();
    std::lock_guard Lock(ExtMutex());
    MenuPages().push_back({Handle, Title, Draw, Status, User});
    return Handle;
}

SplatModHookHandle ApiAddVpadHook(SplatModVpadCallback Cb, void* User) {
    if (!Cb) return 0;
    std::lock_guard Lock(ExtMutex());
    const uint64_t H = AllocateHandle();
    VpadEntries().push_back({H, reinterpret_cast<void*>(Cb), nullptr, User});
    SyncExtFlagsLocked();
    return H;
}

SplatModHookHandle ApiAddKpadProvider(SplatModKpadProvider Provider, void* User) {
    if (!Provider) return 0;
    std::lock_guard Lock(ExtMutex());
    const uint64_t H = AllocateHandle();
    KpadEntries().push_back({H, reinterpret_cast<void*>(Provider), nullptr, User});
    SyncExtFlagsLocked();
    return H;
}

SplatModHookHandle ApiAddAudioTap(SplatModAudioCallback Cb, void* User) {
    if (!Cb) return 0;
    std::lock_guard Lock(ExtMutex());
    const uint64_t H = AllocateHandle();
    AudioEntries().push_back({H, reinterpret_cast<void*>(Cb), nullptr, User});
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
    CaptureEntry() = {H, reinterpret_cast<void*>(Query), reinterpret_cast<void*>(Submit), User};
    SyncExtFlagsLocked();
    return H;
}

SplatModHookHandle ApiAddFrameSwapHook(SplatModFrameSwapCallback Cb, void* User) {
    if (!Cb) return 0;
    std::lock_guard Lock(ExtMutex());
    const uint64_t H = AllocateHandle();
    FrameSwapEntries().push_back({H, reinterpret_cast<void*>(Cb), nullptr, User});
    SyncExtFlagsLocked();
    return H;
}

SplatModHookHandle ApiAddSdlEventHook(SplatModSdlEventCallback Cb, void* User) {
    if (!Cb) return 0;
    std::lock_guard Lock(ExtMutex());
    const uint64_t H = AllocateHandle();
    SdlEventEntries().push_back({H, reinterpret_cast<void*>(Cb), nullptr, User});
    SyncExtFlagsLocked();
    return H;
}

bool ApiUnhookExtension(SplatModHookHandle Handle) {
    if (!Handle) return false;
    if (Renderer::ModRenderBridge::UnregisterCallbacks(Handle)) return true;
    Renderer::Ui::UnregisterMenuPage(Handle);
    std::lock_guard Lock(ExtMutex());
    auto Erase = [Handle](auto& Vec) {
        const size_t Old = Vec.size();
        std::erase_if(Vec, [Handle](const auto& E) { return E.Handle == Handle; });
        return Vec.size() != Old;
    };
    bool Removed = Erase(VpadEntries()) | Erase(KpadEntries()) | Erase(AudioEntries()) | Erase(FrameSwapEntries()) |
                   Erase(SdlEventEntries()) | Erase(MenuPages());
    if (CaptureEntry().Handle == Handle) {
        CaptureEntry() = {};
        Removed = true;
    }
    if (Removed) SyncExtFlagsLocked();
    return Removed;
}

void ResetAllExtensions() {
    Renderer::ModRenderBridge::Clear();
    {
        std::lock_guard Lock(ExtMutex());
        for (const auto& P : MenuPages()) Renderer::Ui::UnregisterMenuPage(P.Handle);
        VpadEntries().clear();
        KpadEntries().clear();
        AudioEntries().clear();
        FrameSwapEntries().clear();
        SdlEventEntries().clear();
        CaptureEntry() = {};
        MenuPages().clear();
        WindowTitleOverride().clear();
        SyncExtFlagsLocked();
        Detail::HasWindowTitleOverrideFlag.store(false, std::memory_order_release);
    }
    Detail::DualViewFlag.store(false, std::memory_order_relaxed);
    Detail::SuppressCinemaHudFlag.store(false, std::memory_order_relaxed);
    Detail::RelativeMouseGamepadFlag.store(false, std::memory_order_relaxed);
    RelativeMouseChangedFlag().store(false, std::memory_order_relaxed);
    WindowTitleChangedFlag().store(false, std::memory_order_relaxed);
    ScreenModeRequestedFlag().store(false, std::memory_order_relaxed);
    QuitRequestedFlag().store(false, std::memory_order_relaxed);
}

} // namespace ModDetail
} // namespace SplatPortEngine::Runtime::Mods
