#include "Addresses/SndCoreAddrs.hpp"
#include "Cafe/SndCore/SndCoreDetail.hpp"
#include "Core/MemoryAccess.hpp"

#include <cmath>

namespace SplatPortEngine::Runtime::Cafe::SndCoreDetail {

static void AXSetVoiceSrcType(CPUState* Cpu) {
    const int Index = VoiceIndex(Arg(Cpu, 0));
    if (Index >= 0) VoicePool()[Index].SrcType = Arg(Cpu, 1);
}

static void AXSetVoiceSrc(CPUState* Cpu) {
    const int Index = VoiceIndex(Arg(Cpu, 0));
    const uint32_t Addr = Arg(Cpu, 1);
    if (Index < 0 || !Addr || !AudioBytes(Addr, 14u)) return;

    VoicePool()[Index].SrcRatio = static_cast<float>(Read32(Cpu->mem, Addr)) / 65536.0f;
    VoicePool()[Index].PosFrac = static_cast<float>(Read16(Cpu->mem, Addr + 4u)) / 65536.0f;
}

static void AXSetVoiceSrcRatio(CPUState* Cpu) {
    const int Index = VoiceIndex(Arg(Cpu, 0));
    const float Ratio = static_cast<float>(Cpu->f[1]);
    if (Index < 0 || !std::isfinite(Ratio) || Ratio < 0.0f) {
        Ret(Cpu) = static_cast<uint32_t>(-1);
        return;
    }
    if (Ratio > 8.0f) {
        Ret(Cpu) = static_cast<uint32_t>(-2);
        return;
    }
    VoicePool()[Index].SrcRatio = Ratio;
    Ret(Cpu) = 0u;
}

static void AXSetVoiceVe(CPUState* Cpu) {
    const int Index = VoiceIndex(Arg(Cpu, 0));
    const uint32_t Addr = Arg(Cpu, 1);
    if (Index < 0 || !Addr || !AudioBytes(Addr, 4u)) return;

    VoicePool()[Index].Vol = static_cast<float>(Read16(Cpu->mem, Addr)) / 32768.0f;
    VoicePool()[Index].VolDelta = static_cast<float>(static_cast<int16_t>(Read16(Cpu->mem, Addr + 2u))) / 32768.0f;
}

static void AXSetVoiceAdpcm(CPUState* Cpu) {
    const int Index = VoiceIndex(Arg(Cpu, 0));
    const uint32_t Addr = Arg(Cpu, 1);
    if (Index < 0 || !Addr || !AudioBytes(Addr, 0x28u)) return;

    auto& Voice = VoicePool()[Index];
    for (unsigned C = 0; C < 16u; ++C) {
        Voice.AdpcmCoefs[C] = static_cast<int16_t>(Read16(Cpu->mem, Addr + C * 2u));
    }
    Voice.AdpcmPredScale = Read16(Cpu->mem, Addr + 0x22u);
    Voice.AdpcmHist1 = static_cast<int16_t>(Read16(Cpu->mem, Addr + 0x24u));
    Voice.AdpcmHist2 = static_cast<int16_t>(Read16(Cpu->mem, Addr + 0x26u));
    Voice.AdpcmCoefsValid = true;
    Voice.AdpcmSampleValid = false;
}

static void AXSetVoiceAdpcmLoop(CPUState* Cpu) {
    const int Index = VoiceIndex(Arg(Cpu, 0));
    const uint32_t Addr = Arg(Cpu, 1);
    if (Index < 0 || !Addr || !AudioBytes(Addr, 6u)) return;

    auto& Voice = VoicePool()[Index];
    Voice.AdpcmLoopPredScale = Read16(Cpu->mem, Addr);
    // Streaming voices keep their decoder history between consecutive blocks.
    if (!Voice.Type) {
        Voice.AdpcmLoopHist1 = static_cast<int16_t>(Read16(Cpu->mem, Addr + 2u));
        Voice.AdpcmLoopHist2 = static_cast<int16_t>(Read16(Cpu->mem, Addr + 4u));
    }
}

static void AXSetVoiceLoop(CPUState* Cpu) {
    const int Index = VoiceIndex(Arg(Cpu, 0));
    if (Index >= 0) {
        VoicePool()[Index].Loop = Arg(Cpu, 1) != 0u;
        PublishVoice(static_cast<unsigned>(Index));
    }
}

static void AXSetVoiceDeviceMix(CPUState* Cpu) {
    const int Index = VoiceIndex(Arg(Cpu, 0));
    const uint32_t Device = Arg(Cpu, 1);
    const uint32_t DeviceIndex = Arg(Cpu, 2);
    const uint32_t Address = Arg(Cpu, 3);
    if (Index < 0) {
        Ret(Cpu) = static_cast<uint32_t>(-4);
        return;
    }
    if (!Address) {
        Ret(Cpu) = static_cast<uint32_t>(-3);
        return;
    }
    if (Device > 2u) {
        Ret(Cpu) = static_cast<uint32_t>(-1);
        return;
    }
    if (DeviceIndex >= (Device == 0u ? 1u : Device == 1u ? 2u : 4u)) {
        Ret(Cpu) = static_cast<uint32_t>(-2);
        return;
    }

    const unsigned Channels = Device == 0u ? 6u : Device == 1u ? 4u : 1u;
    if (!AudioBytes(Address, Channels * 16u)) {
        Ret(Cpu) = static_cast<uint32_t>(-3);
        return;
    }

    // Four independent buses per channel and device.
    auto& Voice = VoicePool()[Index];
    for (unsigned C = 0; C < Channels; ++C) {
        for (unsigned Bus = 0; Bus < 4u; ++Bus) {
            Voice.DeviceGain[Device][DeviceIndex][C][Bus] =
                static_cast<float>(Read16(Cpu->mem, Address + C * 16u + Bus * 4u)) / 32768.0f;
            Voice.DeviceDelta[Device][DeviceIndex][C][Bus] =
                static_cast<float>(static_cast<int16_t>(Read16(Cpu->mem, Address + C * 16u + Bus * 4u + 2u))) /
                32768.0f;
        }
    }
    Ret(Cpu) = 0u;
}

static void AXSetVoicePriority(CPUState* Cpu) {
    const int Index = VoiceIndex(Arg(Cpu, 0));
    if (Index >= 0) {
        VoicePool()[Index].Priority = Arg(Cpu, 1);
        Write32(Cpu->mem, Arg(Cpu, 0) + 0x1Cu, Arg(Cpu, 1));
    }
}

static void AXSetVoiceMixerSelect(CPUState* Cpu) {
    const int Index = VoiceIndex(Arg(Cpu, 0));
    if (Index < 0 || Arg(Cpu, 1) > 2u) {
        Ret(Cpu) = static_cast<uint32_t>(-1);
        return;
    }
    Write32(Cpu->mem, Arg(Cpu, 0) + 12u, Arg(Cpu, 1));
    Ret(Cpu) = 0u;
}

void RegisterVoiceParams(CPUState* Cpu) {
#ifdef ADDR_AXSetVoiceSrcType
    OsRegister(Cpu, ADDR_AXSetVoiceSrcType, AudioVoiceCall<AXSetVoiceSrcType>);
#endif
#ifdef ADDR_AXSetVoiceSrc
    OsRegister(Cpu, ADDR_AXSetVoiceSrc, AudioVoiceCall<AXSetVoiceSrc>);
#endif
#ifdef ADDR_AXSetVoiceSrcRatio
    OsRegister(Cpu, ADDR_AXSetVoiceSrcRatio, AudioVoiceCall<AXSetVoiceSrcRatio>);
#endif
#ifdef ADDR_AXSetVoiceVe
    OsRegister(Cpu, ADDR_AXSetVoiceVe, AudioVoiceCall<AXSetVoiceVe>);
#endif
#ifdef ADDR_AXSetVoiceAdpcm
    OsRegister(Cpu, ADDR_AXSetVoiceAdpcm, AudioVoiceCall<AXSetVoiceAdpcm>);
#endif
#ifdef ADDR_AXSetVoiceAdpcmLoop
    OsRegister(Cpu, ADDR_AXSetVoiceAdpcmLoop, AudioVoiceCall<AXSetVoiceAdpcmLoop>);
#endif
#ifdef ADDR_AXSetVoiceLoop
    OsRegister(Cpu, ADDR_AXSetVoiceLoop, AudioVoiceCall<AXSetVoiceLoop>);
#endif
#ifdef ADDR_AXSetVoiceDeviceMix
    OsRegister(Cpu, ADDR_AXSetVoiceDeviceMix, AudioVoiceCall<AXSetVoiceDeviceMix>);
#endif
#ifdef ADDR_AXSetVoicePriority
    OsRegister(Cpu, ADDR_AXSetVoicePriority, AudioVoiceCall<AXSetVoicePriority>);
#endif
#ifdef ADDR_AXSetVoiceMixerSelect
    OsRegister(Cpu, ADDR_AXSetVoiceMixerSelect, AudioVoiceCall<AXSetVoiceMixerSelect>);
#endif
}

} // namespace SplatPortEngine::Runtime::Cafe::SndCoreDetail
