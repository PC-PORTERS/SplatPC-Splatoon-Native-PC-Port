#pragma once

#include "Core/Dispatch.hpp"
#include "SplatModApi.hpp"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <string>
#include <utility>
#include <vector>

namespace SplatPortEngine::Runtime::Mods::ModDetail {

inline std::string& ActiveModId() {
    thread_local std::string Id;
    return Id;
}

struct ActiveModScope {
    std::string Prev;
    explicit ActiveModScope(const std::string& Id) : Prev(ActiveModId()) { ActiveModId() = Id; }
    ~ActiveModScope() { ActiveModId() = std::move(Prev); }
};

enum class GuestSlotKind { Manifest, BodyTrampoline, Dispatch };

struct GuestHookNode {
    uint64_t Handle{0};
    unsigned int Priority{0};
    SplatModGuestHook Callback{nullptr};
    void* OrigStub{nullptr};
    std::string OwnerModId;
};

struct GuestHookSlot {
    uint32_t GuestAddr{0};
    GuestSlotKind Kind{GuestSlotKind::Manifest};
    std::vector<GuestHookNode> Nodes;
    GuestHookFn PrevRawHook{nullptr};
    void* BodyFn{nullptr};
    std::atomic<HostFunc> CapturedOrig{nullptr};
    void* OrigTrampoline{nullptr};
    uint64_t TrampolineId{0};
    void* Bridge{nullptr};
    HostFunc PrevDispatch{nullptr};
};

std::mutex& HookMutex();
CPUState*& DispatchCpuPtr();
uint64_t AllocateHandle();

SplatModHookHandle ApiHookGuest(uint32_t GuestAddr, SplatModGuestHook Hook, SplatModGuestOrig* OutOrig,
                                unsigned int Priority);
bool ApiUnhookGuest(SplatModHookHandle Handle);
bool ApiCallGuest(CPUState* Cpu, uint32_t GuestAddr, const uint32_t* Args, uint32_t ArgCount, uint32_t* OutR3);

SplatModHookHandle ApiHookNative(void* Target, void* Detour, void** OutOrig, unsigned int Priority);
bool ApiUnhookNative(SplatModHookHandle Handle);

void ResetAllGuestHooksLocked();
void ResetAllNativeHooksLocked();
void RemoveGuestHooksByOwnerLocked(const std::string& ModId);
void RemoveNativeHooksByOwnerLocked(const std::string& ModId);
bool IsModDeletionPendingLocked(const std::string& ModId, const std::filesystem::path& FilePath);
void ResetAllExtensions();
bool ResetExtensionsByOwner(const std::string& ModId);

void ApiSetDualViewActive(bool Active);
void ApiSetSuppressCinemaHud(bool Suppress);
void ApiSetRelativeMouseInGamepad(bool Enable);
void ApiSetWindowTitle(const char* Title);
void ApiRequestScreenMode(int Mode);
int ApiCurrentScreenMode();
void ApiRequestPhoto();
void ApiRequestQuit();
void ApiOpenMenuPage(SplatModHookHandle PageHandle);
void ApiCloseMenu();
SplatModHookHandle ApiSetRenderHook(const SplatModRenderCallbacks* Callbacks, void* User);

} // namespace SplatPortEngine::Runtime::Mods::ModDetail
