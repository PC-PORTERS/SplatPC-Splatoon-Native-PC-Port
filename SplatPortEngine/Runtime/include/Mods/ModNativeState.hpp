#pragma once

#include "Mods/ModLoader.hpp"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace SplatPortEngine::Runtime::Mods::ModDetail {

struct LoadedMod {
    void* LibHandle{nullptr};
    std::string Path;
    std::string Id;
    std::string Name;
    std::string Version;
    std::string Author;
    SplatModEarlyInitFn EarlyInit{nullptr};
    SplatModInitFn Init{nullptr};
    SplatModShutdownFn Shutdown{nullptr};
    bool Enabled{true};
    bool Initialized{false};
};

std::mutex& ModMutex();
std::vector<LoadedMod>& LoadedMods();
std::unordered_set<std::string>& DisabledModIds();
void CloseLib(void* Lib);
bool TryLoadModLocked(const std::filesystem::path& FilePath, LoadedMod*& OutMod);

struct NativeHookNode {
    uint64_t Handle{0};
    unsigned int Priority{0};
    void* Detour{nullptr};
    void* OrigStub{nullptr};
    std::string OwnerModId;
};

struct NativeHookSlot {
    void* Target{nullptr};
    void* EntryStub{nullptr};
    void* OrigTrampoline{nullptr};
    uint64_t TrampolineId{0};
    std::vector<NativeHookNode> Nodes;
};

struct ExtensionEntry {
    uint64_t Handle{0};
    void* Callback{nullptr};
    void* Extra{nullptr};
    void* User{nullptr};
    std::string OwnerModId;
};

SplatModHookHandle ApiAddMenuPage(const char* Title, SplatModMenuPageCallback Draw, SplatModMenuStatusCallback Status,
                                  void* User);
SplatModHookHandle ApiAddVpadHook(SplatModVpadCallback Cb, void* User);
SplatModHookHandle ApiAddKpadProvider(SplatModKpadProvider Provider, void* User);
SplatModHookHandle ApiAddAudioTap(SplatModAudioCallback Cb, void* User);
SplatModHookHandle ApiSetFrameCapture(SplatModCaptureQuery Query, SplatModCaptureSubmit Submit, void* User);
SplatModHookHandle ApiAddFrameSwapHook(SplatModFrameSwapCallback Cb, void* User);
SplatModHookHandle ApiAddSdlEventHook(SplatModSdlEventCallback Cb, void* User);
SplatModHookHandle ApiSetRenderHook(const SplatModRenderCallbacks* Callbacks, void* User);
bool ApiUnhookExtension(SplatModHookHandle Handle);
void ApiSetDualViewActive(bool Active);
void ApiSetSuppressCinemaHud(bool Suppress);
void ApiSetRelativeMouseInGamepad(bool Enable);
void ApiSetWindowTitle(const char* Title);
void ApiRequestScreenMode(int ScreenMode);
int ApiCurrentScreenMode();
void ApiRequestPhoto();
void ApiRequestQuit();
void ApiOpenMenuPage(SplatModHookHandle PageHandle);
void ApiCloseMenu();

} // namespace SplatPortEngine::Runtime::Mods::ModDetail
