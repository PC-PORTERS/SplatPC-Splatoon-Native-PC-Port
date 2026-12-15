#pragma once

#include "SplatModApi.hpp"

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

namespace SplatPortEngine::Runtime::Mods {

struct ModSummary {
    std::string Id;
    std::string Name;
    std::string Version;
    std::string Author;
    std::string FileName;
    bool Enabled{true};
    bool Initialized{false};
};

struct ModMenuPageView {
    uint64_t Handle{0};
    std::string OwnerModId;
    std::string Title;
    SplatModMenuPageCallback Draw{nullptr};
    SplatModMenuStatusCallback Status{nullptr};
    void* User{nullptr};
};

namespace Detail {
extern std::atomic<bool> HasVpadHooksFlag;
extern std::atomic<bool> HasKpadProvidersFlag;
extern std::atomic<bool> HasAudioTapsFlag;
extern std::atomic<bool> HasFrameCaptureFlag;
extern std::atomic<bool> HasFrameSwapHooksFlag;
extern std::atomic<bool> HasSdlEventHooksFlag;
extern std::atomic<bool> DualViewFlag;
extern std::atomic<bool> SuppressCinemaHudFlag;
extern std::atomic<bool> RelativeMouseGamepadFlag;
extern std::atomic<bool> HasWindowTitleOverrideFlag;

void DispatchVpadHooks(uint8_t* Mem);
bool DispatchKpadProvider(uint32_t Chan, SplatModProPad* OutPad);
void DispatchAudioTaps(const float* StereoFrames, uint32_t FrameCount);
void DispatchFrameSwapHooks(uint8_t* Mem, uint64_t SwapCount);
bool DispatchSdlEventHooks(const void* SdlEvent);
} // namespace Detail

int LoadAndEarlyInit(int Argc, char** Argv, uint32_t GameRevision);
void InitMods(CPUState* Cpu);
void ShutdownMods();

bool LoadModFromPath(const char* Path, uint32_t GameRevision);
void SetModsDirForTest(const char* Dir);
void SetDispatchCpuForTest(CPUState* Cpu);
void UnloadModsForTest();
const SplatModHost* HostApi();

bool HasMods();
std::vector<ModSummary> ListMods();
std::vector<ModMenuPageView> ListMenuPages();

bool IsModEnabled(const std::string& ModId);
bool SetModEnabled(const std::string& ModId, bool Enabled, std::string* OutError = nullptr);
bool DeleteMod(const std::string& ModId, std::string* OutError = nullptr);
std::string ConsumeLastModError();
size_t RescanMods();

inline bool HasVpadHooks() {
    return Detail::HasVpadHooksFlag.load(std::memory_order_relaxed);
}
inline void OnVpadRead(uint8_t* Mem) {
    if (Detail::HasVpadHooksFlag.load(std::memory_order_relaxed)) Detail::DispatchVpadHooks(Mem);
}

inline bool HasKpadProviders() {
    return Detail::HasKpadProvidersFlag.load(std::memory_order_relaxed);
}
inline bool PollKpadProvider(uint32_t Chan, SplatModProPad* OutPad) {
    return Detail::HasKpadProvidersFlag.load(std::memory_order_relaxed) && Detail::DispatchKpadProvider(Chan, OutPad);
}

inline void OnAudioFrames(const float* StereoFrames, uint32_t FrameCount) {
    if (Detail::HasAudioTapsFlag.load(std::memory_order_relaxed)) Detail::DispatchAudioTaps(StereoFrames, FrameCount);
}

inline bool HasFrameCapture() {
    return Detail::HasFrameCaptureFlag.load(std::memory_order_relaxed);
}
bool QueryFrameCapture(uint32_t* OutView, uint32_t* OutWidth, uint32_t* OutHeight);
void SubmitCapturedFrame(const uint8_t* Rgba, uint32_t Width, uint32_t Height);

inline void OnFrameSwap(uint8_t* Mem, uint64_t SwapCount) {
    if (Detail::HasFrameSwapHooksFlag.load(std::memory_order_relaxed)) {
        Detail::DispatchFrameSwapHooks(Mem, SwapCount);
    }
}
inline bool OnSdlEvent(const void* SdlEvent) {
    return Detail::HasSdlEventHooksFlag.load(std::memory_order_relaxed) && Detail::DispatchSdlEventHooks(SdlEvent);
}

inline bool IsDualViewActive() {
    return Detail::DualViewFlag.load(std::memory_order_relaxed);
}
inline bool IsSuppressCinemaHud() {
    return Detail::SuppressCinemaHudFlag.load(std::memory_order_relaxed);
}
inline bool IsRelativeMouseInGamepad() {
    return Detail::RelativeMouseGamepadFlag.load(std::memory_order_relaxed);
}
bool ConsumeRelativeMouseChanged();

bool HasWindowTitleOverride();
bool CopyWindowTitleOverride(std::string& OutTitle);
bool ConsumeWindowTitleChanged();

bool ConsumeScreenModeRequest(int* OutMode);
void NoteScreenMode(int Mode);
int CurrentScreenMode();
bool ConsumeQuitRequest();
bool ConsumeOpenMenuPageRequest(uint64_t* OutHandle);
bool ConsumeCloseMenuRequest();

void SetSceneTypeProvider(int (*Provider)());
int GetActiveSceneType();

} // namespace SplatPortEngine::Runtime::Mods
