#include "Mods/ModHookState.hpp"
#include "Mods/ModNativeState.hpp"
#include "Mods/Trampoline.hpp"
#include "Utils.hpp"

#include <algorithm>

namespace SplatPortEngine::Runtime::Mods::ModDetail {

static std::unordered_map<void*, std::unique_ptr<NativeHookSlot>>& NativeSlots() {
    static std::unordered_map<void*, std::unique_ptr<NativeHookSlot>> Map;
    return Map;
}

static std::unordered_map<uint64_t, void*>& NativeHandleToTarget() {
    static std::unordered_map<uint64_t, void*> Map;
    return Map;
}

SplatModHookHandle ApiHookNative(void* Target, void* Detour, void** OutOrig, unsigned int Priority) {
    if (!Target || !Detour) return 0;
    std::lock_guard Lock(HookMutex());
    const uint64_t Handle = AllocateHandle();

    if (const auto It = NativeSlots().find(Target); It != NativeSlots().end()) {
        auto& Slot = It->second;
        const auto Pos = std::upper_bound(Slot->Nodes.begin(), Slot->Nodes.end(), Priority,
                                          [](unsigned int P, const NativeHookNode& N) { return P < N.Priority; });
        const size_t InsertIdx = size_t(Pos - Slot->Nodes.begin());
        void* BelowTarget = (InsertIdx == 0) ? Slot->OrigTrampoline : Slot->Nodes[InsertIdx - 1].Detour;
        void* OrigStub = CreateJumpStub(BelowTarget);
        void* AboveStub = (InsertIdx == Slot->Nodes.size()) ? Slot->EntryStub : Slot->Nodes[InsertIdx].OrigStub;
        if (!OrigStub || !PatchJumpStubTarget(AboveStub, Detour)) return 0;
        Slot->Nodes.insert(Pos, {Handle, Priority, Detour, OrigStub, ActiveModId()});
        NativeHandleToTarget()[Handle] = Target;
        if (OutOrig) *OutOrig = OrigStub;
        return Handle;
    }

    auto Slot = std::make_unique<NativeHookSlot>();
    Slot->Target = Target;
    Slot->EntryStub = CreateJumpStub(Detour);
    if (!Slot->EntryStub) return 0;
    if (!InstallNativeTrampoline(Target, Slot->EntryStub, &Slot->OrigTrampoline, &Slot->TrampolineId)) {
        Utils::TraceLog(Utils::LogLevel::Warning, "mods", "Failed native trampoline at %p", Target);
        return 0;
    }
    void* OrigStub = CreateJumpStub(Slot->OrigTrampoline);
    if (!OrigStub) {
        RemoveNativeTrampoline(Slot->TrampolineId);
        return 0;
    }
    Slot->Nodes.push_back({Handle, Priority, Detour, OrigStub, ActiveModId()});
    NativeSlots().emplace(Target, std::move(Slot));
    NativeHandleToTarget()[Handle] = Target;
    if (OutOrig) *OutOrig = OrigStub;
    return Handle;
}

static bool RemoveNativeHookLocked(uint64_t Handle) {
    const auto Hit = NativeHandleToTarget().find(Handle);
    if (Hit == NativeHandleToTarget().end()) return false;
    void* Target = Hit->second;
    NativeHandleToTarget().erase(Hit);

    const auto Sit = NativeSlots().find(Target);
    if (Sit == NativeSlots().end()) return false;
    auto& Slot = Sit->second;

    size_t Idx = Slot->Nodes.size();
    for (size_t I = 0; I < Slot->Nodes.size(); ++I) {
        if (Slot->Nodes[I].Handle == Handle) {
            Idx = I;
            break;
        }
    }
    if (Idx == Slot->Nodes.size()) return false;

    Slot->Nodes.erase(Slot->Nodes.begin() + ptrdiff_t(Idx));
    if (Slot->Nodes.empty()) {
        RemoveNativeTrampoline(Slot->TrampolineId);
        NativeSlots().erase(Sit);
    } else if (Idx == Slot->Nodes.size()) {
        PatchJumpStubTarget(Slot->EntryStub, Slot->Nodes.back().Detour);
    } else {
        void* NewBelow = (Idx == 0) ? Slot->OrigTrampoline : Slot->Nodes[Idx - 1].Detour;
        PatchJumpStubTarget(Slot->Nodes[Idx].OrigStub, NewBelow);
    }
    return true;
}

bool ApiUnhookNative(SplatModHookHandle Handle) {
    if (!Handle) return false;
    std::lock_guard Lock(HookMutex());
    return RemoveNativeHookLocked(Handle);
}

void ResetAllNativeHooksLocked() {
    std::vector<uint64_t> Handles;
    Handles.reserve(NativeHandleToTarget().size());
    for (const auto& [H, _] : NativeHandleToTarget()) Handles.push_back(H);
    for (uint64_t H : Handles) RemoveNativeHookLocked(H);
}

void RemoveNativeHooksByOwnerLocked(const std::string& ModId) {
    if (ModId.empty()) return;
    std::vector<uint64_t> Handles;
    for (const auto& [Target, Slot] : NativeSlots()) {
        (void)Target;
        if (!Slot) continue;
        for (const auto& Node : Slot->Nodes) {
            if (Node.OwnerModId == ModId) Handles.push_back(Node.Handle);
        }
    }
    for (uint64_t H : Handles) RemoveNativeHookLocked(H);
}

} // namespace SplatPortEngine::Runtime::Mods::ModDetail
