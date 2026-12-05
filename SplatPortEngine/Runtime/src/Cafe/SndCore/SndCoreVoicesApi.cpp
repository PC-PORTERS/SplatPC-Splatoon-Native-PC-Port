#include "Addresses/SndCoreAddrs.hpp"
#include "Cafe/SndCore/SndCoreDetail.hpp"
#include "Core/MemoryAccess.hpp"

namespace SplatPortEngine::Runtime::Cafe::SndCoreDetail {

static void AXAcquireVoiceEx(CPUState* Cpu) {
    Ret(Cpu) = AxAcquireVoice(Cpu, Arg(Cpu, 0), Arg(Cpu, 1), Arg(Cpu, 2));
}

static void AXFreeVoice(CPUState* Cpu) {
    const uint32_t Handle = Arg(Cpu, 0);
    const int Index = VoiceIndex(Handle);
    if (Index < 0) return;

    AxVoiceState& Voice = VoicePool()[Index];
    Voice.Playing = false;
    Voice.Active = false;
    Voice.Priority = 0u;
    Write32(Cpu->mem, Handle + 4u, 0u);
    Write32(Cpu->mem, Handle + 0x1Cu, 0u);
}

static void AXSetVoiceState(CPUState* Cpu) {
    const int Index = VoiceIndex(Arg(Cpu, 0));
    if (Index < 0) return;
    VoicePool()[Index].Playing = (Arg(Cpu, 1) == AxVoiceStateRunning);
    PublishVoice(static_cast<unsigned>(Index));
}

static void AXSetVoiceType(CPUState* Cpu) {
    const int Index = VoiceIndex(Arg(Cpu, 0));
    if (Index >= 0) VoicePool()[Index].Type = static_cast<uint16_t>(Arg(Cpu, 1));
}

static void AXUserIsProtected(CPUState* Cpu) {
    Ret(Cpu) = 0u;
}

static void AXGetNumVoices(CPUState* Cpu) {
    uint32_t Count = 0;
    const AxVoiceState* Voices = VoicePool();
    for (uint32_t I = 0; I < AxVoiceCount; ++I) {
        if (Voices[I].Active.load() && Voices[I].Playing.load()) ++Count;
    }
    Ret(Cpu) = Count;
}

static void AXGetDroppedVoiceCount(CPUState* Cpu) {
    Ret(Cpu) = DroppedVoices();
}

static void AXGetDspLoad(CPUState* Cpu) {
    Cpu->f[1] = 0.0;
}

static void AXGetDeviceMode(CPUState* Cpu) {
    const uint32_t Device = Arg(Cpu, 0);
    const uint32_t Out = Arg(Cpu, 1);
    if (Device >= 3u || !Out || !AudioBytes(Out, 4u)) {
        Ret(Cpu) = static_cast<uint32_t>(-1);
        return;
    }
    Write32(Cpu->mem, Out, Device == 2u ? 5u : 0u);
    Ret(Cpu) = 0u;
}

void RegisterVoices(CPUState* Cpu) {
#ifdef ADDR_AXAcquireVoiceEx
    OsRegister(Cpu, ADDR_AXAcquireVoiceEx, AXAcquireVoiceEx);
#endif
#ifdef ADDR_AXFreeVoice
    OsRegister(Cpu, ADDR_AXFreeVoice, AudioVoiceCall<AXFreeVoice>);
#endif
#ifdef ADDR_AXSetVoiceState
    OsRegister(Cpu, ADDR_AXSetVoiceState, AudioVoiceCall<AXSetVoiceState>);
#endif
#ifdef ADDR_AXSetVoiceType
    OsRegister(Cpu, ADDR_AXSetVoiceType, AudioVoiceCall<AXSetVoiceType>);
#endif
#ifdef ADDR_AXUserIsProtected
    OsRegister(Cpu, ADDR_AXUserIsProtected, AudioVoiceCall<AXUserIsProtected>);
#endif
#ifdef ADDR_AXGetNumVoices
    OsRegister(Cpu, ADDR_AXGetNumVoices, AudioVoiceCall<AXGetNumVoices>);
#endif
#ifdef ADDR_AXGetDroppedVoiceCount
    OsRegister(Cpu, ADDR_AXGetDroppedVoiceCount, AudioVoiceCall<AXGetDroppedVoiceCount>);
#endif
#ifdef ADDR_AXGetDspLoad
    OsRegister(Cpu, ADDR_AXGetDspLoad, AudioVoiceCall<AXGetDspLoad>);
#endif
#ifdef ADDR_AXGetDeviceMode
    OsRegister(Cpu, ADDR_AXGetDeviceMode, AudioVoiceCall<AXGetDeviceMode>);
#endif
}

} // namespace SplatPortEngine::Runtime::Cafe::SndCoreDetail
