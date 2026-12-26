#include "Core/HostBridgeWiring.hpp"
#include "Cafe/Gx2.hpp"
#include "Cafe/Vpad.hpp"
#include "Core/MemoryAccess.hpp"
#include "Core/Paths.hpp"
#include "Core/Reservations.hpp"
#include "Core/ScreenMode.hpp"
#include "Core/Settings.hpp"
#include "Gx2/AsyncContext.hpp"
#include "Gx2/FrameInterp.hpp"
#include "Gx2/RenderApi.hpp"
#include "Gx2/WriteWatch.hpp"
#include "HostBridge.hpp"
#include "Mods/ModLoader.hpp"
#include "Ui/DisplaySettings.hpp"
#include "Ui/ImGuiOverlay.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace SplatPortEngine::Runtime {

namespace Detail {

static const char* ResolveRuntimeDir(const char* Name, void*) {
    if (!Name) return "";
    static thread_local std::string Buffer;
    if (std::strcmp(Name, "mods") == 0)
        Buffer = ResolveModsDirectory().string();
    else if (std::strcmp(Name, "settings") == 0)
        Buffer = ResolveSettingsPath().string();
    else if (std::strcmp(Name, "content") == 0)
        Buffer = ResolveContentRoot().string();
    else if (std::strcmp(Name, "save") == 0)
        Buffer = ResolveSaveRoot().string();
    else if (std::strcmp(Name, "shader_cache") == 0)
        Buffer = (ExeDirectory() / "vulkan_cache").string();
    else if (std::strcmp(Name, "screenshots") == 0)
        Buffer = (ExeDirectory() / "Screenshots").string();
    else
        Buffer = (ExeDirectory() / Name).string();
    return Buffer.c_str();
}

static bool ConsumeGameSettingsSave(void*) {
    const auto& Cfg = Renderer::Ui::GetDisplayConfig();
    auto Cur = Settings::Get();
    const int Rate = Cfg.Fps180.load(std::memory_order_relaxed)
                         ? 180
                         : (Cfg.Fps120.load(std::memory_order_relaxed) ? 120 : (Cur.FrameRate == 30 ? 30 : 60));
    const bool Full = Cfg.Fullscreen.load(std::memory_order_relaxed);
    const bool Bord = Cfg.Borderless.load(std::memory_order_relaxed);
    const bool Gsync = Cfg.Gsync.load(std::memory_order_relaxed);
    const int Af = Renderer::Ui::SanitizeAnisotropy(Cfg.AnisotropicFiltering.load(std::memory_order_relaxed));
    const bool Perf = Renderer::Ui::IsPerfOverlayVisible();
    const bool Simple = Renderer::Ui::IsSimpleOverlayVisible();
    const float ImGuiScale = std::clamp(Cfg.ImGuiScale.load(std::memory_order_relaxed), 0.5f, 3.0f);
    const int ResIdx = std::clamp(Cfg.ResolutionIndex.load(std::memory_order_relaxed), 0,
                                  static_cast<int>(Settings::Resolution::Count) - 1);
    const bool AsyncCompile = Cfg.AsyncShaderCompile.load(std::memory_order_relaxed);
    if (Cur.Fullscreen == Full && Cur.Borderless == Bord && Cur.Gsync == Gsync && Cur.FrameRate == Rate &&
        Cur.AnisotropicFiltering == Af && Cur.FpsOverlay == Perf && Cur.SimpleOverlay == Simple &&
        Cur.AsyncShaderCompile == AsyncCompile && std::abs(Cur.ImGuiScale - ImGuiScale) <= 0.001f &&
        Cur.ResolutionIndex == ResIdx) {
        return false;
    }
    Cur.Fullscreen = Full;
    Cur.Borderless = Bord;
    Cur.Gsync = Gsync;
    Cur.FrameRate = Rate;
    Cur.AnisotropicFiltering = Af;
    Cur.FpsOverlay = Perf;
    Cur.SimpleOverlay = Simple;
    Cur.ImGuiScale = ImGuiScale;
    Cur.ResolutionIndex = ResIdx;
    Cur.AsyncShaderCompile = AsyncCompile;
    Settings::Set(Cur);
    return true;
}

static void SyncAudioMute(bool Muted, void*) {
    static float SavedVolume = 1.0f;
    if (Muted) {
        const float Cur = Settings::GVolume.load(std::memory_order_relaxed);
        if (Cur > 0.0f) SavedVolume = Cur;
        Settings::GVolume.store(0.0f, std::memory_order_relaxed);
    } else {
        Settings::GVolume.store(SavedVolume > 0.0f ? SavedVolume : Settings::Get().Volume / 100.0f,
                                std::memory_order_relaxed);
    }
}

static bool IsAnyGuestInputHeld(uint8_t*, void*) {
    return CurrentTouchState.Touched;
}

static void DispatchModSwapHooks(uint8_t* Mem, uint64_t SwapCount, void*) {
    Mods::OnFrameSwap(Mem, SwapCount);
}
static bool DispatchModSdlEventHooks(const void* Ev, void*) {
    return Mods::OnSdlEvent(Ev);
}
static bool QueryModCapture(uint32_t* OutView, uint32_t* OutW, uint32_t* OutH, void*) {
    return Mods::QueryFrameCapture(OutView, OutW, OutH);
}
static void SubmitModCapture(const uint8_t* Rgba, uint32_t W, uint32_t H, void*) {
    Mods::SubmitCapturedFrame(Rgba, W, H);
}
static void ListModsCb(std::vector<Renderer::HostModEntry>& OutMods, void*) {
    const auto Loaded = Mods::ListMods();
    OutMods.clear();
    OutMods.reserve(Loaded.size());
    for (const auto& M : Loaded) {
        OutMods.push_back({M.Id, M.Name, M.Version, M.Author, M.FileName, M.Enabled, M.Initialized, M.MainPage});
    }
}
static bool SetModEnabledCb(const char* ModId, bool Enabled, std::string* OutError, void*) {
    return ModId && Mods::SetModEnabled(ModId, Enabled, OutError);
}
static bool DeleteModCb(const char* ModId, std::string* OutError, void*) {
    return ModId && Mods::DeleteMod(ModId, OutError);
}
static void ConsumeModErrorCb(std::string& OutError, void*) {
    OutError = Mods::ConsumeLastModError();
}
static size_t RescanModsCb(void*) {
    return Mods::RescanMods();
}

static bool IsDualViewActive(void*) {
    return Mods::IsDualViewActive();
}
static int CurrentScreenModeCb(void*) {
    return static_cast<int>(CurrentScreenMode.load(std::memory_order_relaxed));
}
static void RequestQuitCb(void*) {
    Renderer::Gx2::StopRenderThread();
    Renderer::Gx2::FinishGpuWork();
    Mods::ShutdownMods();
    Renderer::Gx2::ShutdownRenderer();
    Renderer::Gx2::WaitCacheWrites(2000u);
    std::fflush(nullptr);
    std::_Exit(0);
}
static void OnResolutionChanged(uint32_t W, uint32_t H, void*) {
    auto& Cfg = Renderer::Ui::GetDisplayConfig();
    Cfg.TargetWidth.store(W, std::memory_order_relaxed);
    Cfg.TargetHeight.store(H, std::memory_order_relaxed);
}
static void OpenOnlineLoginDialog(void*) {
    Renderer::Ui::OpenSettingsTab("Online Account");
    Renderer::Ui::SetMenuOpen(true);
}
static void QueryRenderBeginCb(uint32_t Addr, void*) {
    Cafe::Gx2QueryRenderBegin(Addr);
}
static void QueryRenderEndCb(uint32_t Addr, uint64_t Serial, void*) {
    Cafe::Gx2QueryRenderEnd(Addr, Serial);
}
static void QueryRenderPublishedCb(uint32_t Addr, uint64_t Samples, void*) {
    Cafe::Gx2QueryRenderPublished(Addr, Samples);
}
static uint32_t SpinBudgetUsCb(uint32_t DefaultUs, void*) {
    return DefaultUs;
}
static bool MemoryAccessibleCb(const uint8_t* Mem, uint32_t Addr, uint64_t Size, void*) {
    return MemoryAccessible(Mem, Addr, Size);
}
static void WriteGuestMemoryCb(uint8_t* Mem, uint32_t Addr, const void* Bytes, uint32_t Size, void*) {
    WriteMemory(Mem, Addr, Bytes, Size);
}

static bool WriteWatchReplayCheck() {
    return Renderer::Gx2::FrameInterp::IsReplaying();
}

static void WriteWatchInstallObserver(uint8_t* Mem, void (*Callback)(uint32_t, uint32_t, void*) noexcept, void* User) {
    SetWriteObserver(WriteObserver{Mem, Callback, User});
}

} // namespace Detail

void InstallRendererHostBridge() {
    Renderer::HostCallbacks Cb{};
    Cb.ResolveRuntimeDir = &Detail::ResolveRuntimeDir;
    Cb.ConsumeGameSettingsSave = &Detail::ConsumeGameSettingsSave;
    Cb.SyncAudioMute = &Detail::SyncAudioMute;
    Cb.IsAnyGuestInputHeld = &Detail::IsAnyGuestInputHeld;
    Cb.DispatchModSwapHooks = &Detail::DispatchModSwapHooks;
    Cb.DispatchModSdlEventHooks = &Detail::DispatchModSdlEventHooks;
    Cb.QueryModCapture = &Detail::QueryModCapture;
    Cb.SubmitModCapture = &Detail::SubmitModCapture;
    Cb.ListMods = &Detail::ListModsCb;
    Cb.SetModEnabled = &Detail::SetModEnabledCb;
    Cb.DeleteMod = &Detail::DeleteModCb;
    Cb.ConsumeModError = &Detail::ConsumeModErrorCb;
    Cb.RescanMods = &Detail::RescanModsCb;
    Cb.IsDualViewActive = &Detail::IsDualViewActive;
    Cb.CurrentScreenMode = &Detail::CurrentScreenModeCb;
    Cb.RequestQuit = &Detail::RequestQuitCb;
    Cb.OnResolutionChanged = &Detail::OnResolutionChanged;
    Cb.OpenOnlineLoginDialog = &Detail::OpenOnlineLoginDialog;
    Cb.QueryRenderBegin = &Detail::QueryRenderBeginCb;
    Cb.QueryRenderEnd = &Detail::QueryRenderEndCb;
    Cb.QueryRenderPublished = &Detail::QueryRenderPublishedCb;
    Cb.SpinBudgetUs = &Detail::SpinBudgetUsCb;
    Cb.MemoryAccessible = &Detail::MemoryAccessibleCb;
    Cb.WriteGuestMemory = &Detail::WriteGuestMemoryCb;
    Renderer::SetHostCallbacks(Cb);
}

void InstallWriteWatchIntegration(CPUState*) {
    Renderer::Gx2::SetWriteWatchHooks(&Detail::WriteWatchReplayCheck, &Detail::WriteWatchInstallObserver);
}

} // namespace SplatPortEngine::Runtime
