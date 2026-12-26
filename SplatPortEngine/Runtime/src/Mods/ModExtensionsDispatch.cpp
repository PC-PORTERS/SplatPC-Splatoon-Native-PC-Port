#include "Gx2/RenderApi.hpp"
#include "ModRenderBridge.hpp"
#include "Mods/ModHookState.hpp"
#include "Mods/ModLoader.hpp"
#include "Mods/ModNativeState.hpp"

#include <mutex>
#include <string>
#include <vector>

namespace SplatPortEngine::Runtime::Mods::ModDetail {

std::mutex& ExtMutex();
std::vector<ExtensionEntry>& VpadEntries();
std::vector<ExtensionEntry>& KpadEntries();
std::vector<ExtensionEntry>& AudioEntries();
std::vector<ExtensionEntry>& FrameSwapEntries();
std::vector<ExtensionEntry>& SdlEventEntries();
ExtensionEntry& CaptureEntry();
std::string& WindowTitleOverride();
std::atomic<bool>& RelativeMouseChangedFlag();
std::atomic<bool>& WindowTitleChangedFlag();
std::atomic<bool>& ScreenModeRequestedFlag();
std::atomic<int>& RequestedScreenModeVal();
std::atomic<int>& CurrentScreenModeAtomic();
std::atomic<bool>& QuitRequestedFlag();
std::atomic<uint64_t>& OpenMenuPageReq();
std::atomic<bool>& CloseMenuReq();
std::vector<std::pair<uint64_t, std::string>>& RenderHooks();
void UnregisterRenderHooksForOwner(const std::string& Owner);
void EnsureOwnerScopeInvokerRegistered();

} // namespace SplatPortEngine::Runtime::Mods::ModDetail

namespace SplatPortEngine::Runtime::Mods {

void Detail::DispatchVpadHooks(uint8_t* Mem) {
    std::vector<ModDetail::ExtensionEntry> Copy;
    {
        std::lock_guard Lock(ModDetail::ExtMutex());
        Copy = ModDetail::VpadEntries();
    }
    for (const auto& E : Copy) {
        ModDetail::ActiveModScope Scope(E.OwnerModId);
        reinterpret_cast<SplatModVpadCallback>(E.Callback)(Mem, E.User);
    }
}

bool Detail::DispatchKpadProvider(uint32_t Chan, SplatModProPad* OutPad) {
    if (!OutPad) return false;
    std::vector<ModDetail::ExtensionEntry> Copy;
    {
        std::lock_guard Lock(ModDetail::ExtMutex());
        Copy = ModDetail::KpadEntries();
    }
    for (const auto& E : Copy) {
        ModDetail::ActiveModScope Scope(E.OwnerModId);
        if (reinterpret_cast<SplatModKpadProvider>(E.Callback)(Chan, OutPad, E.User)) return true;
    }
    return false;
}

void Detail::DispatchAudioTaps(const float* StereoFrames, uint32_t FrameCount) {
    if (!StereoFrames || FrameCount == 0) return;
    thread_local std::vector<ModDetail::ExtensionEntry> Copy;
    {
        std::lock_guard Lock(ModDetail::ExtMutex());
        Copy = ModDetail::AudioEntries();
    }
    for (const auto& E : Copy) {
        ModDetail::ActiveModScope Scope(E.OwnerModId);
        reinterpret_cast<SplatModAudioCallback>(E.Callback)(StereoFrames, FrameCount, E.User);
    }
}

void Detail::DispatchFrameSwapHooks(uint8_t* Mem, uint64_t SwapCount) {
    thread_local std::vector<ModDetail::ExtensionEntry> Copy;
    {
        std::lock_guard Lock(ModDetail::ExtMutex());
        Copy = ModDetail::FrameSwapEntries();
    }
    for (const auto& E : Copy) {
        ModDetail::ActiveModScope Scope(E.OwnerModId);
        reinterpret_cast<SplatModFrameSwapCallback>(E.Callback)(Mem, SwapCount, E.User);
    }
}

bool Detail::DispatchSdlEventHooks(const void* SdlEvent) {
    if (!SdlEvent) return false;
    thread_local std::vector<ModDetail::ExtensionEntry> Copy;
    {
        std::lock_guard Lock(ModDetail::ExtMutex());
        Copy = ModDetail::SdlEventEntries();
    }
    for (const auto& E : Copy) {
        ModDetail::ActiveModScope Scope(E.OwnerModId);
        if (reinterpret_cast<SplatModSdlEventCallback>(E.Callback)(SdlEvent, E.User)) return true;
    }
    return false;
}

std::vector<ModMenuPageView> ListMenuPages() {
    std::lock_guard Lock(ModDetail::ModMutex());
    std::vector<ModMenuPageView> Out;
    for (const auto& M : ModDetail::LoadedMods()) {
        if (M.MenuPage.Handle != 0u) {
            Out.push_back(M.MenuPage);
        }
    }
    return Out;
}

bool QueryFrameCapture(uint32_t* OutView, uint32_t* OutWidth, uint32_t* OutHeight) {
    if (!OutView || !OutWidth || !OutHeight) return false;
    ModDetail::ExtensionEntry Copy{};
    {
        std::lock_guard Lock(ModDetail::ExtMutex());
        Copy = ModDetail::CaptureEntry();
    }
    if (!Copy.Callback) return false;
    ModDetail::ActiveModScope Scope(Copy.OwnerModId);
    return reinterpret_cast<SplatModCaptureQuery>(Copy.Callback)(OutView, OutWidth, OutHeight, Copy.User);
}

void SubmitCapturedFrame(const uint8_t* Rgba, uint32_t Width, uint32_t Height) {
    if (!Rgba || !Width || !Height) return;
    ModDetail::ExtensionEntry Copy{};
    {
        std::lock_guard Lock(ModDetail::ExtMutex());
        Copy = ModDetail::CaptureEntry();
    }
    if (Copy.Extra) {
        ModDetail::ActiveModScope Scope(Copy.OwnerModId);
        reinterpret_cast<SplatModCaptureSubmit>(Copy.Extra)(Rgba, Width, Height, Copy.User);
    }
}

bool ConsumeRelativeMouseChanged() {
    return ModDetail::RelativeMouseChangedFlag().exchange(false, std::memory_order_acq_rel);
}
bool HasWindowTitleOverride() {
    return Detail::HasWindowTitleOverrideFlag.load(std::memory_order_acquire);
}
bool CopyWindowTitleOverride(std::string& OutTitle) {
    std::lock_guard Lock(ModDetail::ExtMutex());
    if (ModDetail::WindowTitleOverride().empty()) return false;
    OutTitle = ModDetail::WindowTitleOverride();
    return true;
}
bool ConsumeWindowTitleChanged() {
    return ModDetail::WindowTitleChangedFlag().exchange(false, std::memory_order_acq_rel);
}
bool ConsumeScreenModeRequest(int* OutMode) {
    if (!ModDetail::ScreenModeRequestedFlag().exchange(false, std::memory_order_acq_rel)) return false;
    if (OutMode) *OutMode = ModDetail::RequestedScreenModeVal().load(std::memory_order_relaxed);
    return true;
}
void NoteScreenMode(int Mode) {
    ModDetail::CurrentScreenModeAtomic().store(Mode, std::memory_order_relaxed);
}
int CurrentScreenMode() {
    return ModDetail::CurrentScreenModeAtomic().load(std::memory_order_relaxed);
}
bool ConsumeQuitRequest() {
    return ModDetail::QuitRequestedFlag().exchange(false, std::memory_order_acq_rel);
}
bool ConsumeOpenMenuPageRequest(uint64_t* OutHandle) {
    const uint64_t H = ModDetail::OpenMenuPageReq().exchange(0, std::memory_order_acq_rel);
    if (H == 0) return false;
    if (OutHandle) *OutHandle = H;
    return true;
}
bool ConsumeCloseMenuRequest() {
    return ModDetail::CloseMenuReq().exchange(false, std::memory_order_acq_rel);
}

namespace ModDetail {

void ApiSetDualViewActive(bool Active) {
    Detail::DualViewFlag.store(Active, std::memory_order_relaxed);
}
void ApiSetSuppressCinemaHud(bool Suppress) {
    Detail::SuppressCinemaHudFlag.store(Suppress, std::memory_order_relaxed);
}
void ApiSetRelativeMouseInGamepad(bool Enable) {
    Detail::RelativeMouseGamepadFlag.store(Enable, std::memory_order_relaxed);
    RelativeMouseChangedFlag().store(true, std::memory_order_release);
}
void ApiSetWindowTitle(const char* Title) {
    {
        std::lock_guard Lock(ExtMutex());
        if (Title && *Title) {
            WindowTitleOverride() = Title;
            Detail::HasWindowTitleOverrideFlag.store(true, std::memory_order_release);
        } else {
            WindowTitleOverride().clear();
            Detail::HasWindowTitleOverrideFlag.store(false, std::memory_order_release);
        }
    }
    WindowTitleChangedFlag().store(true, std::memory_order_release);
}
void ApiRequestScreenMode(int Mode) {
    RequestedScreenModeVal().store(Mode == SPLATMOD_SCREEN_GAMEPAD ? SPLATMOD_SCREEN_GAMEPAD : SPLATMOD_SCREEN_TV,
                                   std::memory_order_relaxed);
    ScreenModeRequestedFlag().store(true, std::memory_order_release);
}
int ApiCurrentScreenMode() {
    return CurrentScreenModeAtomic().load(std::memory_order_relaxed);
}
void ApiRequestPhoto() {
    Renderer::Gx2::RequestPhoto();
}
void ApiRequestQuit() {
    QuitRequestedFlag().store(true, std::memory_order_release);
}
void ApiOpenMenuPage(SplatModHookHandle PageHandle) {
    if (!PageHandle) return;
    OpenMenuPageReq().store(PageHandle, std::memory_order_release);
}
void ApiCloseMenu() {
    CloseMenuReq().store(true, std::memory_order_release);
}
SplatModHookHandle ApiSetRenderHook(const SplatModRenderCallbacks* Callbacks, void* User) {
    if (!Callbacks) {
        UnregisterRenderHooksForOwner(ActiveModId());
        return 0;
    }
    EnsureOwnerScopeInvokerRegistered();
    const std::string Owner = ActiveModId();
    return Renderer::ModRenderBridge::RegisterCallbacks(*Callbacks, User, Owner, [&](SplatModHookHandle Handle) {
        if (Handle != 0) {
            std::lock_guard Lock(ExtMutex());
            RenderHooks().emplace_back(Handle, Owner);
        }
    });
}

} // namespace ModDetail

} // namespace SplatPortEngine::Runtime::Mods
