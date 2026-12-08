#include "Mods/ModHookState.hpp"
#include "Core/Dispatch.hpp"
#include "Mods/Trampoline.hpp"
#include "Utils.hpp"

#include <algorithm>
#include <cstring>

namespace SplatPortEngine::Runtime::Mods::ModDetail {

using GuestBodyFn = void (*)(CPUState* __restrict, uint8_t* __restrict);

static std::unordered_map<uint32_t, std::shared_ptr<GuestHookSlot>>& GuestSlots() {
    static std::unordered_map<uint32_t, std::shared_ptr<GuestHookSlot>> Map;
    return Map;
}

static std::unordered_map<uint64_t, uint32_t>& GuestHandleToAddr() {
    static std::unordered_map<uint64_t, uint32_t> Map;
    return Map;
}

std::mutex& HookMutex() {
    static std::mutex M;
    return M;
}

CPUState*& DispatchCpuPtr() {
    static CPUState* Cpu = nullptr;
    return Cpu;
}

uint64_t AllocateHandle() {
    static std::atomic<uint64_t> Next{1};
    return Next.fetch_add(1u, std::memory_order_relaxed);
}

static void GuestOrigDispatcher(CPUState* Cpu, uintptr_t Cookie) {
    const uint64_t Handle = uint64_t(Cookie);
    SplatModGuestHook NextCb = nullptr;
    uint32_t GuestAddr = 0;
    GuestSlotKind Kind = GuestSlotKind::Manifest;
    GuestHookFn PrevRaw = nullptr;
    HostFunc ManifestOrig = nullptr;
    void* BodyFn = nullptr;
    void* OrigTrampoline = nullptr;
    HostFunc PrevDispatch = nullptr;
    bool InvokeBottom = false;

    {
        std::lock_guard Lock(HookMutex());
        const auto Hit = GuestHandleToAddr().find(Handle);
        if (Hit == GuestHandleToAddr().end()) return;
        const auto Sit = GuestSlots().find(Hit->second);
        if (Sit == GuestSlots().end()) return;
        const auto& Slot = Sit->second;
        GuestAddr = Slot->GuestAddr;
        for (size_t I = 0; I < Slot->Nodes.size(); ++I) {
            if (Slot->Nodes[I].Handle != Handle) continue;
            if (I > 0) {
                NextCb = Slot->Nodes[I - 1].Callback;
            } else {
                InvokeBottom = true;
                Kind = Slot->Kind;
                PrevRaw = Slot->PrevRawHook;
                ManifestOrig = Slot->CapturedOrig.load(std::memory_order_acquire);
                BodyFn = Slot->BodyFn;
                OrigTrampoline = Slot->OrigTrampoline;
                PrevDispatch = Slot->PrevDispatch;
            }
            break;
        }
    }

    if (NextCb) {
        NextCb(Cpu, GuestAddr);
        return;
    }
    if (!InvokeBottom || !Cpu) return;

    switch (Kind) {
    case GuestSlotKind::Manifest:
        if (PrevRaw)
            PrevRaw(Cpu, GuestAddr, ManifestOrig);
        else if (ManifestOrig)
            ManifestOrig(Cpu);
        else if (BodyFn)
            reinterpret_cast<GuestBodyFn>(BodyFn)(Cpu, Cpu->mem);
        break;
    case GuestSlotKind::BodyTrampoline:
        if (OrigTrampoline) reinterpret_cast<GuestBodyFn>(OrigTrampoline)(Cpu, Cpu->mem);
        break;
    case GuestSlotKind::Dispatch:
        if (PrevDispatch) PrevDispatch(Cpu);
        break;
    }
}

static void Tier1ManifestEntry(CPUState* Cpu, uint32_t GuestAddr, HostFunc Orig) {
    SplatModGuestHook TopCb = nullptr;
    GuestHookFn PrevRaw = nullptr;
    {
        std::lock_guard Lock(HookMutex());
        if (const auto It = GuestSlots().find(GuestAddr); It != GuestSlots().end()) {
            auto& Slot = It->second;
            if (Orig) Slot->CapturedOrig.store(Orig, std::memory_order_release);
            if (!Slot->Nodes.empty())
                TopCb = Slot->Nodes.back().Callback;
            else
                PrevRaw = Slot->PrevRawHook;
        }
    }
    if (TopCb)
        TopCb(Cpu, GuestAddr);
    else if (PrevRaw)
        PrevRaw(Cpu, GuestAddr, Orig);
    else if (Orig)
        Orig(Cpu);
}

static void GuestBodyDispatcher(CPUState* Cpu, uint8_t* Mem, uint32_t GuestAddr, void*) {
    SplatModGuestHook TopCb = nullptr;
    void* OrigTrampoline = nullptr;
    {
        std::lock_guard Lock(HookMutex());
        if (const auto It = GuestSlots().find(GuestAddr); It != GuestSlots().end()) {
            if (!It->second->Nodes.empty())
                TopCb = It->second->Nodes.back().Callback;
            else
                OrigTrampoline = It->second->OrigTrampoline;
        }
    }
    if (TopCb)
        TopCb(Cpu, GuestAddr);
    else if (OrigTrampoline)
        reinterpret_cast<GuestBodyFn>(OrigTrampoline)(Cpu, Mem);
}

static void GuestDispatchDispatcher(CPUState* Cpu, uint32_t GuestAddr, void* PrevHostFn) {
    SplatModGuestHook TopCb = nullptr;
    {
        std::lock_guard Lock(HookMutex());
        if (const auto It = GuestSlots().find(GuestAddr); It != GuestSlots().end() && !It->second->Nodes.empty()) {
            TopCb = It->second->Nodes.back().Callback;
        }
    }
    if (TopCb)
        TopCb(Cpu, GuestAddr);
    else if (PrevHostFn)
        reinterpret_cast<HostFunc>(PrevHostFn)(Cpu);
}

SplatModHookHandle ApiHookGuest(uint32_t GuestAddr, SplatModGuestHook Hook, SplatModGuestOrig* OutOrig,
                                unsigned int Priority) {
    if (!Hook || (GuestAddr & 3u) != 0) return 0;
    std::lock_guard Lock(HookMutex());
    const uint64_t Handle = AllocateHandle();
    void* OrigStub = CreateGuestOrigStub(uintptr_t(Handle), reinterpret_cast<void*>(&GuestOrigDispatcher));
    if (!OrigStub) return 0;

    if (const auto Existing = GuestSlots().find(GuestAddr); Existing != GuestSlots().end()) {
        auto& Nodes = Existing->second->Nodes;
        const auto Pos = std::upper_bound(Nodes.begin(), Nodes.end(), Priority,
                                          [](unsigned int P, const GuestHookNode& N) { return P < N.Priority; });
        Nodes.insert(Pos, {Handle, Priority, Hook, OrigStub, ActiveModId()});
        GuestHandleToAddr()[Handle] = GuestAddr;
        if (OutOrig) *OutOrig = reinterpret_cast<SplatModGuestOrig>(OrigStub);
        return Handle;
    }

    auto Slot = std::make_shared<GuestHookSlot>();
    Slot->GuestAddr = GuestAddr;
    bool ManifestHooked = false;
    void* BodyFn = FindGuestBody(GuestAddr, &ManifestHooked);

    if (BodyFn && ManifestHooked) {
        Slot->Kind = GuestSlotKind::Manifest;
        Slot->BodyFn = BodyFn;
        Slot->PrevRawHook = GetGuestHook(GuestAddr);
        if (!SetGuestHook(GuestAddr, &Tier1ManifestEntry)) return 0;
    } else if (BodyFn) {
        Slot->Kind = GuestSlotKind::BodyTrampoline;
        Slot->BodyFn = BodyFn;
        Slot->Bridge = CreateGuestBodyBridge(GuestAddr, nullptr, reinterpret_cast<void*>(&GuestBodyDispatcher));
        if (!Slot->Bridge ||
            !InstallNativeTrampoline(BodyFn, Slot->Bridge, &Slot->OrigTrampoline, &Slot->TrampolineId)) {
            Utils::TraceLog(Utils::LogLevel::Warning, "mods", "Failed guest body trampoline at 0x%08X", GuestAddr);
            return 0;
        }
    } else {
        auto* Cpu = DispatchCpuPtr();
        const uint32_t Idx = GuestAddr >> 2;
        if (!Cpu || !Cpu->dispatch_table || Idx >= Cpu->dispatch_size || !Cpu->dispatch_table[Idx]) {
            Utils::TraceLog(Utils::LogLevel::Warning, "mods", "Cannot hook unmapped guest 0x%08X", GuestAddr);
            return 0;
        }
        Slot->Kind = GuestSlotKind::Dispatch;
        Slot->PrevDispatch = Cpu->dispatch_table[Idx];
        Slot->Bridge = CreateDispatchBridge(GuestAddr, reinterpret_cast<void*>(Slot->PrevDispatch),
                                            reinterpret_cast<void*>(&GuestDispatchDispatcher));
        if (!Slot->Bridge) return 0;
        Cpu->dispatch_table[Idx] = reinterpret_cast<HostFunc>(Slot->Bridge);
    }

    Slot->Nodes.push_back({Handle, Priority, Hook, OrigStub, ActiveModId()});
    GuestSlots().emplace(GuestAddr, std::move(Slot));
    GuestHandleToAddr()[Handle] = GuestAddr;
    if (OutOrig) *OutOrig = reinterpret_cast<SplatModGuestOrig>(OrigStub);
    return Handle;
}

static bool RemoveGuestHookLocked(uint64_t Handle) {
    const auto Hit = GuestHandleToAddr().find(Handle);
    if (Hit == GuestHandleToAddr().end()) return false;
    const uint32_t Addr = Hit->second;
    GuestHandleToAddr().erase(Hit);
    const auto Sit = GuestSlots().find(Addr);
    if (Sit == GuestSlots().end()) return false;
    auto& Slot = Sit->second;
    std::erase_if(Slot->Nodes, [Handle](const GuestHookNode& N) { return N.Handle == Handle; });
    if (Slot->Nodes.empty()) {
        if (Slot->Kind == GuestSlotKind::Manifest)
            SetGuestHook(Addr, Slot->PrevRawHook);
        else if (Slot->Kind == GuestSlotKind::BodyTrampoline)
            RemoveNativeTrampoline(Slot->TrampolineId);
        else if (auto* Cpu = DispatchCpuPtr(); Cpu && Cpu->dispatch_table && (Addr >> 2) < Cpu->dispatch_size) {
            Cpu->dispatch_table[Addr >> 2] = Slot->PrevDispatch;
        }
        GuestSlots().erase(Sit);
    }
    return true;
}

bool ApiUnhookGuest(SplatModHookHandle Handle) {
    if (!Handle) return false;
    std::lock_guard Lock(HookMutex());
    return RemoveGuestHookLocked(Handle);
}

void ResetAllGuestHooksLocked() {
    std::vector<uint64_t> Handles;
    Handles.reserve(GuestHandleToAddr().size());
    for (const auto& [H, _] : GuestHandleToAddr()) Handles.push_back(H);
    for (uint64_t H : Handles) RemoveGuestHookLocked(H);
}

void RemoveGuestHooksByOwnerLocked(const std::string& ModId) {
    if (ModId.empty()) return;
    std::vector<uint64_t> Handles;
    for (const auto& [Addr, Slot] : GuestSlots()) {
        (void)Addr;
        if (!Slot) continue;
        for (const auto& Node : Slot->Nodes) {
            if (Node.OwnerModId == ModId) Handles.push_back(Node.Handle);
        }
    }
    for (uint64_t H : Handles) RemoveGuestHookLocked(H);
}

} // namespace SplatPortEngine::Runtime::Mods::ModDetail
