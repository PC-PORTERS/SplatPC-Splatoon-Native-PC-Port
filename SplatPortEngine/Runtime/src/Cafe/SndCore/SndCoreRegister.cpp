#include "Addresses/SndCoreAddrs.hpp"
#include "Cafe/SndCore/SndCoreDetail.hpp"

namespace SplatPortEngine::Runtime::Cafe {
namespace SndCoreDetail {

static void AXGetSwapProfile(CPUState* Cpu) {
    Ret(Cpu) = 0u;
}
[[maybe_unused]] static void AXIsInit(CPUState* Cpu) {
    Ret(Cpu) = AxInited().load() ? 1u : 0u;
}
[[maybe_unused]] static void AXGetInputSamplesPerSec(CPUState* Cpu) {
    Ret(Cpu) = AxSampleRate;
}
[[maybe_unused]] static void AXGetInputSamplesPerFrame(CPUState* Cpu) {
    Ret(Cpu) = AxFrameSamples;
}
[[maybe_unused]] static void AXGetMasterVolume(CPUState* Cpu) {
    Ret(Cpu) = 0x8000u;
}
[[maybe_unused]] static void AXSetMasterVolume(CPUState* Cpu) {
    (void)Cpu;
}
[[maybe_unused]] static void AXGetOutputMode(CPUState* Cpu) {
    Ret(Cpu) = 1u;
}
[[maybe_unused]] static void AXSetOutputMode(CPUState* Cpu) {
    (void)Cpu;
}

static void RegisterCommonQueries(CPUState* Cpu) {
#ifdef ADDR_AXGetSwapProfile
    OsRegister(Cpu, ADDR_AXGetSwapProfile, AXGetSwapProfile);
#endif
#ifdef ADDR_AXIsInit
    OsRegister(Cpu, ADDR_AXIsInit, AXIsInit);
#endif
#ifdef ADDR_AXGetInputSamplesPerSec
    OsRegister(Cpu, ADDR_AXGetInputSamplesPerSec, AXGetInputSamplesPerSec);
#endif
#ifdef ADDR_AXGetInputSamplesPerFrame
    OsRegister(Cpu, ADDR_AXGetInputSamplesPerFrame, AXGetInputSamplesPerFrame);
#endif
#ifdef ADDR_AXGetMasterVolume
    OsRegister(Cpu, ADDR_AXGetMasterVolume, AXGetMasterVolume);
#endif
#ifdef ADDR_AXSetMasterVolume
    OsRegister(Cpu, ADDR_AXSetMasterVolume, AXSetMasterVolume);
#endif
#ifdef ADDR_AXGetOutputMode
    OsRegister(Cpu, ADDR_AXGetOutputMode, AXGetOutputMode);
#endif
#ifdef ADDR_AXSetOutputMode
    OsRegister(Cpu, ADDR_AXSetOutputMode, AXSetOutputMode);
#endif
}

} // namespace SndCoreDetail

void RegisterSndCore(CPUState* Cpu) {
    SndCoreDetail::RegisterDevice(Cpu);
    SndCoreDetail::RegisterCommonQueries(Cpu);
    SndCoreDetail::RegisterCallbacks(Cpu);
    SndCoreDetail::RegisterVoices(Cpu);
    SndCoreDetail::RegisterVoiceOffsets(Cpu);
    SndCoreDetail::RegisterVoiceParams(Cpu);
    SndCoreDetail::RegisterAdpcm(Cpu);
    SndCoreDetail::RegisterFilters(Cpu);
    SndCoreDetail::RegisterRemote(Cpu);
}

} // namespace SplatPortEngine::Runtime::Cafe
