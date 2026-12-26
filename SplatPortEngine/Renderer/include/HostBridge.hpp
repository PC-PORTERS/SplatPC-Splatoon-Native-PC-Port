#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace SplatPortEngine::Renderer {

struct HostModEntry {
    std::string Id;
    std::string Name;
    std::string Version;
    std::string Author;
    std::string FileName;
    bool Enabled{true};
    bool Initialized{false};
    uint64_t MainPage{0};
};

// Callbacks supplied by Runtime so Renderer stays decoupled from OS, audio, and mod hosting.
struct HostCallbacks {
    void* User{nullptr};

    const char* (*ResolveRuntimeDir)(const char* Name, void* User){nullptr};
    bool (*ConsumeGameSettingsSave)(void* User){nullptr};
    void (*SyncAudioMute)(bool Muted, void* User){nullptr};
    bool (*IsAnyGuestInputHeld)(uint8_t* Mem, void* User){nullptr};

    void (*DispatchModSwapHooks)(uint8_t* Mem, uint64_t SwapCount, void* User){nullptr};
    bool (*DispatchModSdlEventHooks)(const void* SdlEvent, void* User){nullptr};
    bool (*QueryModCapture)(uint32_t* OutView, uint32_t* OutWidth, uint32_t* OutHeight, void* User){nullptr};
    void (*SubmitModCapture)(const uint8_t* Rgba, uint32_t Width, uint32_t Height, void* User){nullptr};
    void (*ListMods)(std::vector<HostModEntry>& OutMods, void* User){nullptr};
    bool (*SetModEnabled)(const char* ModId, bool Enabled, std::string* OutError, void* User){nullptr};
    bool (*DeleteMod)(const char* ModId, std::string* OutError, void* User){nullptr};
    void (*ConsumeModError)(std::string& OutError, void* User){nullptr};
    size_t (*RescanMods)(void* User){nullptr};

    bool (*IsDualViewActive)(void* User){nullptr};
    int (*CurrentScreenMode)(void* User){nullptr};
    void (*RequestQuit)(void* User){nullptr};
    void (*OnResolutionChanged)(uint32_t Width, uint32_t Height, void* User){nullptr};
    void (*OpenOnlineLoginDialog)(void* User){nullptr};

    void (*QueryRenderBegin)(uint32_t Addr, void* User){nullptr};
    void (*QueryRenderEnd)(uint32_t Addr, uint64_t Serial, void* User){nullptr};
    void (*QueryRenderPublished)(uint32_t Addr, uint64_t Samples, void* User){nullptr};
    uint32_t (*SpinBudgetUs)(uint32_t DefaultUs, void* User){nullptr};
    bool (*MemoryAccessible)(const uint8_t* Mem, uint32_t Addr, uint64_t Size, void* User){nullptr};
    void (*WriteGuestMemory)(uint8_t* Mem, uint32_t Addr, const void* Bytes, uint32_t Size, void* User){nullptr};
};

void SetHostCallbacks(const HostCallbacks& Callbacks);
const HostCallbacks& GetHostCallbacks();

} // namespace SplatPortEngine::Renderer
