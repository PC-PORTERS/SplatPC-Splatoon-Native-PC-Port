#include "Gx2/RenderApi.hpp"
#include "Mods/ModNativeState.hpp"
#include "ModRenderBridge.hpp"
#include "Mods/ModLoader.hpp"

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
std::vector<ModMenuPageView>& MenuPages();
ExtensionEntry& CaptureEntry();
std::string& WindowTitleOverride();
std::atomic<bool>& RelativeMouseChangedFlag();
std::atomic<bool>& WindowTitleChangedFlag();
std::atomic<bool>& ScreenModeRequestedFlag();
std::atomic<int>& RequestedScreenModeVal();
std::atomic<int>& CurrentScreenModeAtomic();
std::atomic<bool>& QuitRequestedFlag();

} // namespace SplatPortEngine::Runtime::Mods::ModDetail

namespace SplatPortEngine::Runtime::Mods {

void Detail::DispatchVpadHooks(uint8_t* Mem) {
    std::vector<ModDetail::ExtensionEntry> Copy;
    {
        std::lock_guard Lock(ModDetail::ExtMutex());
        Copy = ModDetail::VpadEntries();
    }
    for (const auto& E : Copy) reinterpret_cast<SplatModVpadCallback>(E.Callback)(Mem, E.User);
}

bool Detail::DispatchKpadProvider(uint32_t Chan, SplatModProPad* OutPad) {
    if (!OutPad) return false;
    std::vector<ModDetail::ExtensionEntry> Copy;
    {
        std::lock_guard Lock(ModDetail::ExtMutex());
        Copy = ModDetail::KpadEntries();
    }
    for (const auto& E : Copy) {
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
    for (const auto& E : Copy) reinterpret_cast<SplatModAudioCallback>(E.Callback)(StereoFrames, FrameCount, E.User);
}

void Detail::DispatchFrameSwapHooks(uint8_t* Mem, uint64_t SwapCount) {
    thread_local std::vector<ModDetail::ExtensionEntry> Copy;
    {
        std::lock_guard Lock(ModDetail::ExtMutex());
        Copy = ModDetail::FrameSwapEntries();
    }
    for (const auto& E : Copy) reinterpret_cast<SplatModFrameSwapCallback>(E.Callback)(Mem, SwapCount, E.User);
}

bool Detail::DispatchSdlEventHooks(const void* SdlEvent) {
    if (!SdlEvent) return false;
    thread_local std::vector<ModDetail::ExtensionEntry> Copy;
    {
        std::lock_guard Lock(ModDetail::ExtMutex());
        Copy = ModDetail::SdlEventEntries();
    }
    for (const auto& E : Copy) {
        if (reinterpret_cast<SplatModSdlEventCallback>(E.Callback)(SdlEvent, E.User)) return true;
    }
    return false;
}

std::vector<ModMenuPageView> ListMenuPages() {
    std::lock_guard Lock(ModDetail::ExtMutex());
    return ModDetail::MenuPages();
}

bool QueryFrameCapture(uint32_t* OutView, uint32_t* OutWidth, uint32_t* OutHeight) {
    if (!OutView || !OutWidth || !OutHeight) return false;
    ModDetail::ExtensionEntry Copy{};
    {
        std::lock_guard Lock(ModDetail::ExtMutex());
        Copy = ModDetail::CaptureEntry();
    }
    if (!Copy.Callback) return false;
    return reinterpret_cast<SplatModCaptureQuery>(Copy.Callback)(OutView, OutWidth, OutHeight, Copy.User);
}

void SubmitCapturedFrame(const uint8_t* Rgba, uint32_t Width, uint32_t Height) {
    if (!Rgba || !Width || !Height) return;
    ModDetail::ExtensionEntry Copy{};
    {
        std::lock_guard Lock(ModDetail::ExtMutex());
        Copy = ModDetail::CaptureEntry();
    }
    if (Copy.Extra) reinterpret_cast<SplatModCaptureSubmit>(Copy.Extra)(Rgba, Width, Height, Copy.User);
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
SplatModHookHandle ApiSetRenderHook(const SplatModRenderCallbacks* Callbacks, void* User) {
    if (!Callbacks) {
        Renderer::ModRenderBridge::Clear();
        return 0;
    }
    return Renderer::ModRenderBridge::RegisterCallbacks(*Callbacks, User);
}

} // namespace ModDetail

} // namespace SplatPortEngine::Runtime::Mods
