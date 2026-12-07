#include "PlazaSixtyFpsState.hpp"

#include <cstdlib>
#include <cstring>

namespace SplatPortEngine::Mods::PlazaSixtyFps {

namespace Detail {

int EffectiveMode(const ModState& State) {
    if (!State.Enabled.load(std::memory_order_relaxed)) return 0;
    return State.EnvMode;
}

uint32_t ReadManager(const ModState& State, uint8_t* Mem) {
    bool Ok = false;
    const uint32_t Manager = ReadGuestWord(Mem, State.Addrs.RenderManagerGlobal, Ok);
    if (!Ok || Manager == 0u) return 0u;
    if (!State.Host->memory_accessible(Mem, Manager + ManagerFlagsOffset, 4u)) return 0u;
    return Manager;
}

// Skips the plaza half-rate gate so the plaza sim runs every frame.
SPLAT_DEFINE_GUEST_HOOK(HalfRateHook);

void HalfRateHook::Callback(CPUState* Cpu, uint32_t GuestAddr) {
    ModState& State = GetModState();
    const bool Skip =
        EffectiveMode(State) != 0 && GuestAddr == State.Addrs.HalfRateFunction && Cpu->lr == State.Addrs.HalfRateReturn;
    if (Skip) return;
    Orig(Cpu);
}

// Skips the vsync wait when the plaza pacer loop already has a fresh frame.
SPLAT_DEFINE_GUEST_HOOK(VsyncSkipHook);

void VsyncSkipHook::Callback(CPUState* Cpu, uint32_t GuestAddr) {
    (void)GuestAddr;
    ModState& State = GetModState();
    int SceneId = -1;
    const bool CatchUp = EffectiveMode(State) != 0 && Cpu->lr == State.Addrs.WaitLoopCallerLr &&
                         QuerySceneType(Cpu->mem, SceneId) == PlazaSceneType;
    // The host pump of window messages is skipped on catch-up frames; SDL events
    // are still pumped on every swap by the host, so quit detection stays intact.
    if (CatchUp) return;
    Orig(Cpu);
}

// Watches color buffers for staff-roll BC1 encodes to grant keeper credits.
SPLAT_DEFINE_GUEST_HOOK(ColorBufferHook);

void ColorBufferHook::Callback(CPUState* Cpu, uint32_t GuestAddr) {
    (void)GuestAddr;
    ModState& State = GetModState();
    bool Ok = false;
    const uint32_t Format = ReadGuestWord(Cpu->mem, Cpu->r[3] + SurfaceFormatOffset, Ok);
    if (Ok && Format == Bc1EncoderTargetFormat) State.EncodeSeen.store(true, std::memory_order_relaxed);
    Orig(Cpu);
}

// Tracks the guest swap interval for the keeper step calculation.
SPLAT_DEFINE_GUEST_HOOK(SwapIntervalHook);

void SwapIntervalHook::Callback(CPUState* Cpu, uint32_t GuestAddr) {
    (void)GuestAddr;
    GetModState().SwapInterval.store(Cpu->r[3], std::memory_order_relaxed);
    Orig(Cpu);
}

void KeeperUpdate(uint8_t* Mem, float FrameMs) {
    ModState& State = GetModState();
    const int Mode = EffectiveMode(State);
    if (Mode == 0 || !Mem || FrameMs <= 0.0f) return;

    const uint32_t Manager = ReadManager(State, Mem);
    if (Manager == 0u) {
        State.KeeperOwns.store(false, std::memory_order_relaxed);
        return;
    }

    int SceneId = -1;
    const int SceneType = QuerySceneType(Mem, SceneId);

    if (Mode == 1 && State.KeeperOwns.load(std::memory_order_relaxed)) {
        const uint32_t Flags = splatmod_read32(Mem, Manager + ManagerFlagsOffset);
        if (Flags & 1u) splatmod_write32(Mem, Manager + ManagerFlagsOffset, Flags & ~1u);
        State.KeeperOwns.store(false, std::memory_order_relaxed);
    }

    const uint32_t Flags = splatmod_read32(Mem, Manager + ManagerFlagsOffset);
    const bool Owns = State.KeeperOwns.load(std::memory_order_relaxed);
    if ((Flags & 1u) && !Owns) {
        State.KeeperOwns.store(false, std::memory_order_relaxed);
        return;
    }

    const uint32_t Interval = State.SwapInterval.load(std::memory_order_relaxed);
    const double StepMs = 1001.0 / 60.0 * double(Interval > 1u ? Interval : 1u);
    const bool Encoded = State.EncodeSeen.exchange(false, std::memory_order_relaxed);
    const bool Credits = State.Burst.Update(Encoded, SceneType == StaffRollSceneType);
    const bool Twice = State.Keeper.Update(double(FrameMs) / StepMs, (Flags & 1u) ? 2u : 1u) && !Credits;

    const uint32_t Now = splatmod_read32(Mem, Manager + ManagerFlagsOffset);
    if (Twice != bool(Now & 1u)) splatmod_write32(Mem, Manager + ManagerFlagsOffset, Twice ? (Now | 1u) : (Now & ~1u));
    State.KeeperOwns.store(Twice, std::memory_order_relaxed);
}

void OnFrameSwap(uint8_t* Mem, uint64_t SwapCount, void* User) {
    (void)SwapCount;
    (void)User;
    ModState& State = GetModState();
    if (EffectiveMode(State) == 0 || !Mem) return;

    const auto Now = SteadyClock::now();
    float FrameMs = 0.0f;
    if (State.HasLastSwap) {
        FrameMs = std::chrono::duration<float, std::milli>(Now - State.LastSwap).count();
    }
    State.LastSwap = Now;
    State.HasLastSwap = true;
    if (FrameMs <= 0.0f) return;

    KeeperUpdate(Mem, FrameMs);
}

} // namespace Detail

bool ArmPlazaHooks() {
    ModState& State = GetModState();
    if (!State.Addrs.Supported || !State.Host) return false;
    const SplatModHost* Host = State.Host;

    bool Ok = true;
    Ok = Detail::HalfRateHook::InstallAt(Host, State.Addrs.HalfRateFunction, SPLATMOD_PRIORITY_MEDIUM) && Ok;
    Ok = Detail::VsyncSkipHook::InstallAt(Host, State.Addrs.VsyncFunction, SPLATMOD_PRIORITY_MEDIUM) && Ok;
    Ok = Detail::ColorBufferHook::InstallAt(Host, State.Addrs.SetColorBufferFunction, SPLATMOD_PRIORITY_LOW) && Ok;
    Ok = Detail::SwapIntervalHook::InstallAt(Host, State.Addrs.SetSwapIntervalFunction, SPLATMOD_PRIORITY_LOW) && Ok;

    if (Host->add_frame_swap_hook) {
        State.FrameSwapHandle = Host->add_frame_swap_hook(&Detail::OnFrameSwap, nullptr);
        Ok = (State.FrameSwapHandle != 0) && Ok;
    } else {
        Ok = false;
    }

    if (Host->log) {
        Host->log(Ok ? SPLATMOD_LOG_INFO : SPLATMOD_LOG_WARN, "plaza_60fps", "Plaza 60 FPS hooks %s (rev %u)",
                  Ok ? "armed" : "INCOMPLETE", Host->game_revision);
    }
    return Ok;
}

void UnhookPlazaHooks() {
    ModState& State = GetModState();
    Detail::HalfRateHook::Uninstall(State.Host);
    Detail::VsyncSkipHook::Uninstall(State.Host);
    Detail::ColorBufferHook::Uninstall(State.Host);
    Detail::SwapIntervalHook::Uninstall(State.Host);
    if (State.Host && State.Host->unhook_extension && State.FrameSwapHandle != 0) {
        State.Host->unhook_extension(State.FrameSwapHandle);
        State.FrameSwapHandle = 0;
    }
}

} // namespace SplatPortEngine::Mods::PlazaSixtyFps
