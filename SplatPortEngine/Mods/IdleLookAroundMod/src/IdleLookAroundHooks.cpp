#include "IdleLookAroundState.hpp"

namespace SplatPortEngine::Mods::IdleLookAround {

static thread_local int InCtorDepth = 0;
static thread_local int InUpdateDepth = 0;
static thread_local std::string UpdateCallTrace;

static void UpdateIdleLookAround(CPUState* Cpu, uint32_t Motion) {
    ModState& State = GetModState();
    const uint32_t Current = ReadGuestWord(Cpu, Motion + 0x20u);
    const uint32_t OverrideSlot = ReadGuestWord(Cpu, Motion + 0x24u);
    const uint32_t Controller = ReadGuestWord(Cpu, Motion + 0x28u);

    std::lock_guard Lock(State.IdleMutex);
    const auto Registration = State.WaitHoldMap.find(Controller);
    if (Registration == State.WaitHoldMap.end()) return;

    IdleState& Idle = State.IdleMap[Motion];
    if (!State.LookAroundEnabled.load(std::memory_order_relaxed)) {
        if (Idle.Playing) {
            SelectSkeletalClip(Cpu, Registration->second, false);
            WriteLogLine("lookaround motion=%08X disabled mid-clip", Motion);
        }
        Idle = IdleState{};
        return;
    }

    const auto Now = SteadyClock::now();
    if (Current != WaitHoldSlot || OverrideSlot != 0xFFFFFFFFu) {
        // The game switched away: slot 57 must hold WaitHold_Nrml again.
        if (Idle.Playing) {
            SelectSkeletalClip(Cpu, Registration->second, false);
            WriteLogLine("lookaround motion=%08X interrupted current=%u override=%d", Motion, Current,
                         static_cast<int32_t>(OverrideSlot));
        }
        Idle = IdleState{};
        return;
    }

    if (!Idle.Idle) {
        Idle.Idle = true;
        Idle.Since = Now;
    }

    if (Idle.Playing) {
        if (++Idle.Frames < LookAroundFrames) return;
        SelectSkeletalClip(Cpu, Registration->second, false);
        PlayWaitHold(Cpu, Controller);
        Idle.Playing = false;
        WriteLogLine("lookaround motion=%08X finished", Motion);
        return;
    }

    if (Idle.Played || std::chrono::duration<double>(Now - Idle.Since).count() < IdleSeconds) return;

    Idle.Played = true;
    if (!PrepareLookAround(Cpu, Controller, Registration->second)) {
        WriteLogLine("lookaround motion=%08X controller=%08X: clip unavailable", Motion, Controller);
        return;
    }

    SelectSkeletalClip(Cpu, Registration->second, true);
    PlayWaitHold(Cpu, Controller);
    Idle.Playing = true;
    Idle.Frames = 0u;
    WriteLogLine("lookaround motion=%08X controller=%08X started", Motion, Controller);
}

static void MotionCtorCallback(CPUState* Cpu, uint32_t) {
    ModState& State = GetModState();
    const unsigned CallIndex = ++State.CtorCalls;
    const uint32_t Owner = Cpu->r[4];
    if (State.LogFile && CallIndex <= 8u) WriteLogLine("ctor#%u enter %s", CallIndex, FormatCpuRegisters(Cpu).c_str());

    ++InCtorDepth;
    if (State.MotionCtorOrig) State.MotionCtorOrig(Cpu);
    --InCtorDepth;

    const uint32_t Motion = Cpu->r[3];
    if (State.LookAroundEnabled.load(std::memory_order_relaxed)) {
        std::lock_guard Lock(State.IdleMutex);
        State.IdleMap.erase(Motion);
        const uint32_t Primary = ReadGuestWord(Cpu, Motion + 0x28u);
        if (const auto Registration = State.WaitHoldMap.find(Primary); Registration != State.WaitHoldMap.end()) {
            PrepareLookAround(Cpu, Primary, Registration->second);
        }
    }

    if (!State.LogFile || CallIndex > 8u) return;

    WriteLogLine("ctor#%u motion=%08X owner=%08X motion[0..0x40]=%s", CallIndex, Motion, Owner,
                 DumpGuestWords(Cpu, Motion, 0x40u).c_str());
    WriteLogLine("ctor#%u owner+6A8=%08X owner+A0=%08X owner+5C=%08X", CallIndex, ReadGuestWord(Cpu, Owner + 0x6A8u),
                 ReadGuestWord(Cpu, Owner + 0xA0u), ReadGuestWord(Cpu, Owner + 0x5Cu));

    for (uint32_t Field : {0x28u, 0x2Cu}) {
        const uint32_t Controller = ReadGuestWord(Cpu, Motion + Field);
        WriteLogLine("ctor#%u controller+%X=%08X [0..0x80]=%s", CallIndex, Field, Controller,
                     DumpGuestWords(Cpu, Controller, 0x80u).c_str());
    }
}

static void MotionUpdateCallback(CPUState* Cpu, uint32_t) {
    ModState& State = GetModState();
    const uint32_t Motion = Cpu->r[3];
    const uint32_t Before[2] = {ReadGuestWord(Cpu, Motion + 0x20u), ReadGuestWord(Cpu, Motion + 0x24u)};

    ++InUpdateDepth;
    UpdateCallTrace.clear();
    if (State.MotionUpdateOrig) State.MotionUpdateOrig(Cpu);
    --InUpdateDepth;

    UpdateIdleLookAround(Cpu, Motion);

    if (!State.LogFile) return;

    const uint32_t After[2] = {ReadGuestWord(Cpu, Motion + 0x20u), ReadGuestWord(Cpu, Motion + 0x24u)};
    if (Before[0] == After[0] && Before[1] == After[1]) return;

    WriteLogLine("anim motion=%08X current %u(%s)->%u(%s) override %d(%s)->%d(%s)", Motion, Before[0],
                 ResolveAnimName(Cpu, Before[0]).c_str(), After[0], ResolveAnimName(Cpu, After[0]).c_str(),
                 static_cast<int32_t>(Before[1]), ResolveAnimName(Cpu, Before[1]).c_str(),
                 static_cast<int32_t>(After[1]), ResolveAnimName(Cpu, After[1]).c_str());
    if (!UpdateCallTrace.empty()) WriteLogLine("calls %s", UpdateCallTrace.c_str());
}

static SplatModGuestOrig FindControllerOrig(const ModState& State, uint32_t GuestAddr) {
    for (size_t I = 0u; I < State.ActiveControllerSlotCount; ++I) {
        if (State.ControllerSlots[I].GuestAddr == GuestAddr) return State.ControllerSlots[I].Orig;
    }
    return nullptr;
}

static void ControllerCallback(CPUState* Cpu, uint32_t GuestAddr) {
    ModState& State = GetModState();
    if (State.LookAroundEnabled.load(std::memory_order_relaxed) && GuestAddr == State.Addrs.RegisterSlot &&
        InCtorDepth > 0 && Cpu->lr == State.Addrs.CtorRegisterReturn && Cpu->r[4] == WaitHoldSlot &&
        ReadGuestText(Cpu, Cpu->r[5]) == WaitHoldClipName) {
        std::lock_guard Lock(State.IdleMutex);
        State.WaitHoldMap[Cpu->r[3]] = {};
    }

    const SplatModGuestOrig Orig = FindControllerOrig(State, GuestAddr);
    if (!State.LogFile || (InCtorDepth == 0 && InUpdateDepth == 0)) {
        if (Orig) Orig(Cpu);
        return;
    }

    const std::string Args = FormatCpuRegisters(Cpu);
    if (Orig) Orig(Cpu);

    if (InCtorDepth > 0 && State.CtorCalls.load(std::memory_order_relaxed) <= 2u) {
        WriteLogLine("  ctor %08X(%s) -> r3=%08X f1=%g", GuestAddr, Args.c_str(), Cpu->r[3], Cpu->f[1]);
    } else if (InUpdateDepth > 0 && UpdateCallTrace.size() < 4000u) {
        char Head[64];
        std::snprintf(Head, sizeof(Head), "\n    %08X(", GuestAddr);
        char Tail[48];
        std::snprintf(Tail, sizeof(Tail), ") -> r3=%08X", Cpu->r[3]);
        UpdateCallTrace += Head + Args + Tail;
    }
}

bool ArmGuestHooks() {
    ModState& State = GetModState();
    if (State.HooksArmed) return State.HooksComplete;
    if (!State.Addrs.Supported || !State.Host || !State.Host->hook_guest) return false;

    State.MotionCtorHandle = State.Host->hook_guest(State.Addrs.MotionCtor, &MotionCtorCallback, &State.MotionCtorOrig,
                                                    SPLATMOD_PRIORITY_MEDIUM);
    State.MotionUpdateHandle = State.Host->hook_guest(State.Addrs.MotionUpdate, &MotionUpdateCallback,
                                                      &State.MotionUpdateOrig, SPLATMOD_PRIORITY_MEDIUM);
    bool Ok = State.MotionCtorHandle != 0 && State.MotionUpdateHandle != 0;

    State.ActiveControllerSlotCount = 0u;
    if (State.LogFile) {
        for (uint32_t Address : State.Addrs.ControllerFuncs) {
            ControllerHookSlot& Slot = State.ControllerSlots[State.ActiveControllerSlotCount++];
            Slot.GuestAddr = Address;
            Slot.Handle = State.Host->hook_guest(Address, &ControllerCallback, &Slot.Orig, SPLATMOD_PRIORITY_MEDIUM);
            Ok = (Slot.Handle != 0) && Ok;
        }
    } else {
        ControllerHookSlot& Slot = State.ControllerSlots[State.ActiveControllerSlotCount++];
        Slot.GuestAddr = State.Addrs.RegisterSlot;
        Slot.Handle =
            State.Host->hook_guest(State.Addrs.RegisterSlot, &ControllerCallback, &Slot.Orig, SPLATMOD_PRIORITY_MEDIUM);
        Ok = (Slot.Handle != 0) && Ok;
    }

    State.HooksArmed = true;
    State.HooksComplete = Ok;

    const bool Enabled = State.LookAroundEnabled.load(std::memory_order_relaxed);
    WriteLogLine("player animation hooks %s; idle look-around %s (direct handles v4); table %08X count %u",
                 Ok ? "armed" : "INCOMPLETE", Enabled ? "on" : "off", State.Addrs.AnimTable, State.Addrs.AnimCount);
    FlushLogFile();

    if (State.Host->log) {
        State.Host->log(Ok ? SPLATMOD_LOG_INFO : SPLATMOD_LOG_WARN, "idle_lookaround",
                        "Player animation hooks %s; idle look-around %s (rev %u)", Ok ? "armed" : "incomplete",
                        Enabled ? "on" : "off", State.Host->game_revision);
    }
    return Ok;
}

void UnhookAnimHooks() {
    ModState& State = GetModState();
    if (State.Host && State.Host->unhook_guest) {
        if (State.MotionCtorHandle) State.Host->unhook_guest(State.MotionCtorHandle);
        if (State.MotionUpdateHandle) State.Host->unhook_guest(State.MotionUpdateHandle);
        for (size_t I = 0u; I < State.ActiveControllerSlotCount; ++I) {
            if (State.ControllerSlots[I].Handle) State.Host->unhook_guest(State.ControllerSlots[I].Handle);
        }
    }

    State.MotionCtorHandle = 0;
    State.MotionCtorOrig = nullptr;
    State.MotionUpdateHandle = 0;
    State.MotionUpdateOrig = nullptr;
    State.ControllerSlots = {};
    State.ActiveControllerSlotCount = 0u;
    State.HooksArmed = false;
    State.HooksComplete = false;
}

} // namespace SplatPortEngine::Mods::IdleLookAround
