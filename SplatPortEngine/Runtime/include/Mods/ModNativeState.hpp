#pragma once

#include "Mods/ModLoader.hpp"

#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>

namespace SplatPortEngine::Runtime::Mods::ModDetail {

struct NativeHookNode {
    uint64_t Handle{0};
    unsigned int Priority{0};
    void* Detour{nullptr};
    void* OrigStub{nullptr};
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

} // namespace SplatPortEngine::Runtime::Mods::ModDetail
