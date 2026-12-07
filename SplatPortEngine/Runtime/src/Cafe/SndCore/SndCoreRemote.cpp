#include "Addresses/SndCoreAddrs.hpp"
#include "Cafe/SndCore/SndCoreDetail.hpp"

namespace SplatPortEngine::Runtime::Cafe::SndCoreDetail {

static void AXSetVoiceRmtOn(CPUState* Cpu) {
    (void)Cpu;
}
static void AXSetVoiceRmtIIR(CPUState* Cpu) {
    (void)Cpu;
}
static void AXSetVoiceRmtIIRCoefs(CPUState* Cpu) {
    (void)Cpu;
}
[[maybe_unused]] static void AXSetVoiceRmtMix(CPUState* Cpu) {
    (void)Cpu;
}
[[maybe_unused]] static void AXSetVoiceRmtSrc(CPUState* Cpu) {
    (void)Cpu;
}

// Wii Remote speaker output is disabled on host; report zero queued samples
// so the title's 3 ms WPAD-speaker alarm does not read an uninitialized r3.
static void AXRmtGetSamplesLeft(CPUState* Cpu) {
    Ret(Cpu) = 0u;
}
static void AXRmtGetSamples(CPUState* Cpu) {
    Ret(Cpu) = 0u;
}
static void AXRmtAdvancePtr(CPUState* Cpu) {
    Ret(Cpu) = 0u;
}

void RegisterRemote(CPUState* Cpu) {
#ifdef ADDR_AXSetVoiceRmtOn
    OsRegister(Cpu, ADDR_AXSetVoiceRmtOn, AudioVoiceCall<AXSetVoiceRmtOn>);
#endif
#ifdef ADDR_AXSetVoiceRmtIIR
    OsRegister(Cpu, ADDR_AXSetVoiceRmtIIR, AudioVoiceCall<AXSetVoiceRmtIIR>);
#endif
#ifdef ADDR_AXSetVoiceRmtIIRCoefs
    OsRegister(Cpu, ADDR_AXSetVoiceRmtIIRCoefs, AudioVoiceCall<AXSetVoiceRmtIIRCoefs>);
#endif
#ifdef ADDR_AXRmtAdvancePtr
    OsRegister(Cpu, ADDR_AXRmtAdvancePtr, AXRmtAdvancePtr);
#endif
#ifdef ADDR_AXRmtGetSamples
    OsRegister(Cpu, ADDR_AXRmtGetSamples, AXRmtGetSamples);
#endif
#ifdef ADDR_AXRmtGetSamplesLeft
    OsRegister(Cpu, ADDR_AXRmtGetSamplesLeft, AXRmtGetSamplesLeft);
#endif
}

} // namespace SplatPortEngine::Runtime::Cafe::SndCoreDetail
