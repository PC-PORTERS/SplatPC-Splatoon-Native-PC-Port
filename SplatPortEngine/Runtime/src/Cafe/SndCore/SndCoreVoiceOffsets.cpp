#include "Addresses/SndCoreAddrs.hpp"
#include "Cafe/SndCore/SndCoreDetail.hpp"
#include "Core/MemoryAccess.hpp"

#include <cstring>

namespace SplatPortEngine::Runtime::Cafe::SndCoreDetail {

static void AXSetVoiceOffsets(CPUState* Cpu) {
    const int Index = VoiceIndex(Arg(Cpu, 0));
    const uint32_t Address = Arg(Cpu, 1);
    if (Index < 0 || !Address || !AudioBytes(Address, 0x14u)) return;

    auto& Voice = VoicePool()[Index];
    const uint16_t Format = Read16(Cpu->mem, Address);
    const uint16_t FmtAdpcm = static_cast<uint16_t>(VoiceFormat::Adpcm);
    const uint16_t FmtPcm8 = static_cast<uint16_t>(VoiceFormat::Pcm8);
    const uint16_t FmtPcm16 = static_cast<uint16_t>(VoiceFormat::Pcm16);
    if (Format != FmtAdpcm && Format != FmtPcm8 && Format != FmtPcm16) {
        Voice.Playing = false;
        PublishVoice(static_cast<unsigned>(Index));
        return;
    }

    Voice.Format = Format;
    Voice.Loop = Read16(Cpu->mem, Address + 2u) != 0u;
    Voice.LoopOffs = Read32(Cpu->mem, Address + 4u);
    Voice.EndOffs = Read32(Cpu->mem, Address + 8u);
    Voice.PosInt = Read32(Cpu->mem, Address + 12u);
    Voice.PcmAddr = Read32(Cpu->mem, Address + 16u);
    Voice.PosFrac = 0.0f;
    Voice.AdpcmSampleValid = false;

    const uint64_t Last =
        uint64_t(Voice.PcmAddr) +
        (Format == FmtAdpcm ? Voice.EndOffs / 2u : uint64_t(Voice.EndOffs) * (Format == FmtPcm16 ? 2u : 1u));
    if (!Voice.PcmAddr || !AudioBytes(Last, Format == FmtPcm16 ? 2u : 1u)) Voice.Playing = false;
    PublishVoice(static_cast<unsigned>(Index));
}

static void AXGetVoiceOffsets(CPUState* Cpu) {
    const int Index = VoiceIndex(Arg(Cpu, 0));
    const uint32_t Address = Arg(Cpu, 1);
    if (Index < 0 || !Address || !AudioBytes(Address, 0x14u)) return;

    PublishVoice(static_cast<unsigned>(Index));
    std::memmove(Cpu->mem + Address, Cpu->mem + VoiceHandle(static_cast<unsigned>(Index)) + 0x34u, 0x14u);
}

static void AXGetVoiceCurrentOffsetEx(CPUState* Cpu) {
    const int Index = VoiceIndex(Arg(Cpu, 0));
    if (Index < 0) {
        Ret(Cpu) = 0u;
        return;
    }

    const auto& Voice = VoicePool()[Index];
    const int64_t Difference = int64_t(Voice.PcmAddr) - int64_t(Arg(Cpu, 1));
    const int64_t Offset = Voice.Format == static_cast<uint32_t>(VoiceFormat::Adpcm)   ? (Difference * 2)
                           : Voice.Format == static_cast<uint32_t>(VoiceFormat::Pcm16) ? (Difference / 2)
                                                                                       : Difference;
    Ret(Cpu) = static_cast<uint32_t>(int64_t(Voice.PosInt.load()) + Offset);
}

static void AXGetVoiceLoopCount(CPUState* Cpu) {
    const int Index = VoiceIndex(Arg(Cpu, 0));
    Ret(Cpu) = Index >= 0 ? VoicePool()[Index].LoopCount : 0u;
}

static void SetSampleBase(AxVoiceState& Voice, uint32_t Base) {
    const int64_t Bytes = int64_t(Voice.PcmAddr) - int64_t(Base);
    const int64_t Delta = Voice.Format == static_cast<uint32_t>(VoiceFormat::Adpcm)   ? (Bytes * 2)
                          : Voice.Format == static_cast<uint32_t>(VoiceFormat::Pcm16) ? (Bytes / 2)
                                                                                      : Bytes;
    Voice.PosInt = static_cast<uint32_t>(int64_t(Voice.PosInt.load()) + Delta);
    Voice.EndOffs = static_cast<uint32_t>(int64_t(Voice.EndOffs) + Delta);
    Voice.LoopOffs = static_cast<uint32_t>(int64_t(Voice.LoopOffs) + Delta);
    Voice.PcmAddr = Base;
}

static void AXSetVoiceLoopOffsetEx(CPUState* Cpu) {
    const int Index = VoiceIndex(Arg(Cpu, 0));
    if (Index < 0) return;

    auto& Voice = VoicePool()[Index];
    SetSampleBase(Voice, Arg(Cpu, 2));
    Voice.LoopOffs = Arg(Cpu, 1);
    PublishVoice(static_cast<unsigned>(Index));
}

static void AXSetVoiceEndOffsetEx(CPUState* Cpu) {
    const int Index = VoiceIndex(Arg(Cpu, 0));
    if (Index < 0) return;

    auto& Voice = VoicePool()[Index];
    SetSampleBase(Voice, Arg(Cpu, 2));
    Voice.EndOffs = Arg(Cpu, 1);
    PublishVoice(static_cast<unsigned>(Index));
}

void RegisterVoiceOffsets(CPUState* Cpu) {
#ifdef ADDR_AXSetVoiceOffsets
    OsRegister(Cpu, ADDR_AXSetVoiceOffsets, AudioVoiceCall<AXSetVoiceOffsets>);
#endif
#ifdef ADDR_AXGetVoiceOffsets
    OsRegister(Cpu, ADDR_AXGetVoiceOffsets, AudioVoiceCall<AXGetVoiceOffsets>);
#endif
#ifdef ADDR_AXGetVoiceCurrentOffsetEx
    OsRegister(Cpu, ADDR_AXGetVoiceCurrentOffsetEx, AudioVoiceCall<AXGetVoiceCurrentOffsetEx>);
#endif
#ifdef ADDR_AXGetVoiceLoopCount
    OsRegister(Cpu, ADDR_AXGetVoiceLoopCount, AudioVoiceCall<AXGetVoiceLoopCount>);
#endif
#ifdef ADDR_AXSetVoiceLoopOffsetEx
    OsRegister(Cpu, ADDR_AXSetVoiceLoopOffsetEx, AudioVoiceCall<AXSetVoiceLoopOffsetEx>);
#endif
#ifdef ADDR_AXSetVoiceEndOffsetEx
    OsRegister(Cpu, ADDR_AXSetVoiceEndOffsetEx, AudioVoiceCall<AXSetVoiceEndOffsetEx>);
#endif
}

} // namespace SplatPortEngine::Runtime::Cafe::SndCoreDetail
