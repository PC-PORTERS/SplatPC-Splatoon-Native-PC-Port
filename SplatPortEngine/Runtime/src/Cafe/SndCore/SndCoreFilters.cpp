#include "Addresses/SndCoreAddrs.hpp"
#include "Cafe/SndCore/SndCoreDetail.hpp"
#include "Core/MemoryAccess.hpp"
#include "Utils.hpp"
#include "Utils/Math.hpp"

#include <algorithm>
#include <cmath>

namespace SplatPortEngine::Runtime::Cafe::SndCoreDetail {

static bool AxFiltersEnabled() {
    static const bool On = [] {
        const std::string Value = Utils::GetEnv("SPLATPORT_AX_FILTERS");
        return Value.empty() || Value[0] != '0';
    }();
    return On;
}

// AXPBLPF: u16 on, s16 yn1, u16 a0, u16 b0 (Q15): y = a0*x + b0*y[n-1].
static void AXSetVoiceLpf(CPUState* Cpu) {
    const int Index = VoiceIndex(Arg(Cpu, 0));
    const uint32_t Addr = Arg(Cpu, 1);
    if (Index < 0 || !Addr || !AudioBytes(Addr, 8u)) return;

    auto& Voice = VoicePool()[Index];
    Voice.LpfOn = Read16(Cpu->mem, Addr) != 0u;
    Voice.LpfY1 = static_cast<float>(static_cast<int16_t>(Read16(Cpu->mem, Addr + 2u))) / 32768.0f;
    Voice.LpfA0 = static_cast<float>(Read16(Cpu->mem, Addr + 4u)) / 32768.0f;
    Voice.LpfB0 = static_cast<float>(Read16(Cpu->mem, Addr + 6u)) / 32768.0f;
}

static void AXSetVoiceLpfCoefs(CPUState* Cpu) {
    const int Index = VoiceIndex(Arg(Cpu, 0));
    if (Index < 0) return;

    auto& Voice = VoicePool()[Index];
    Voice.LpfA0 = static_cast<float>(Arg(Cpu, 1) & 0xFFFFu) / 32768.0f;
    Voice.LpfB0 = static_cast<float>(Arg(Cpu, 2) & 0xFFFFu) / 32768.0f;
}

// AXComputeLpfCoefs(freq, u16* a0, u16* b0): one-pole low-pass at freq Hz for 32 kHz DSP.
static void AXComputeLpfCoefs(CPUState* Cpu) {
    const double Freq = std::min(static_cast<double>(Arg(Cpu, 0)), 16000.0);
    const double B = 2.0 - std::cos(2.0 * Utils::Pi * Freq / 32000.0);
    const double K = std::clamp(B - std::sqrt(std::max(0.0, B * B - 1.0)), 0.0, 32767.0 / 32768.0);

    const uint32_t A0Ptr = Arg(Cpu, 1);
    const uint32_t B0Ptr = Arg(Cpu, 2);
    if (A0Ptr && AudioBytes(A0Ptr, 2u)) {
        Write16(Cpu->mem, A0Ptr, static_cast<uint16_t>(std::lround((1.0 - K) * 32768.0) & 0xFFFF));
    }
    if (B0Ptr && AudioBytes(B0Ptr, 2u)) {
        Write16(Cpu->mem, B0Ptr, static_cast<uint16_t>(std::lround(K * 32768.0)));
    }
}

// AXPBBIQUAD: u16 on, s16 xn1, xn2, yn1, yn2, b0, b1, b2, a1, a2 (Q14).
static void SetBiquad(AxVoiceState& Voice, int16_t B0, int16_t B1, int16_t B2, int16_t A1, int16_t A2) {
    Voice.BqB0 = static_cast<float>(B0) / 16384.0f;
    Voice.BqB1 = static_cast<float>(B1) / 16384.0f;
    Voice.BqB2 = static_cast<float>(B2) / 16384.0f;
    Voice.BqA1 = static_cast<float>(A1) / 16384.0f;
    Voice.BqA2 = static_cast<float>(A2) / 16384.0f;
}

static void AXSetVoiceBiquad(CPUState* Cpu) {
    const int Index = VoiceIndex(Arg(Cpu, 0));
    const uint32_t Addr = Arg(Cpu, 1);
    if (Index < 0 || !Addr || !AudioBytes(Addr, 20u)) return;

    auto& Voice = VoicePool()[Index];
    auto ReadSigned = [&](uint32_t Offset) { return static_cast<int16_t>(Read16(Cpu->mem, Addr + Offset)); };

    Voice.BiquadOn = Read16(Cpu->mem, Addr) != 0u;
    Voice.BqX1 = static_cast<float>(ReadSigned(2u)) / 32768.0f;
    Voice.BqX2 = static_cast<float>(ReadSigned(4u)) / 32768.0f;
    Voice.BqY1 = static_cast<float>(ReadSigned(6u)) / 32768.0f;
    Voice.BqY2 = static_cast<float>(ReadSigned(8u)) / 32768.0f;
    SetBiquad(Voice, ReadSigned(10u), ReadSigned(12u), ReadSigned(14u), ReadSigned(16u), ReadSigned(18u));
}

static void AXSetVoiceBiquadCoefs(CPUState* Cpu) {
    const int Index = VoiceIndex(Arg(Cpu, 0));
    if (Index < 0) return;

    SetBiquad(VoicePool()[Index], static_cast<int16_t>(Arg(Cpu, 1)), static_cast<int16_t>(Arg(Cpu, 2)),
              static_cast<int16_t>(Arg(Cpu, 3)), static_cast<int16_t>(Arg(Cpu, 4)), static_cast<int16_t>(Arg(Cpu, 5)));
}

float ApplyVoiceFilters(AxVoiceState& Voice, float Sample) {
    if (!AxFiltersEnabled()) return Sample;

    if (Voice.BiquadOn) {
        float Y = Voice.BqB0 * Sample + Voice.BqB1 * Voice.BqX1 + Voice.BqB2 * Voice.BqX2 + Voice.BqA1 * Voice.BqY1 +
                  Voice.BqA2 * Voice.BqY2;
        if (!std::isfinite(Y) || std::fabs(Y) > 8.0f) {
            // Unstable coefficients: drop the filter, not the voice.
            Voice.BiquadOn = false;
            Voice.BqX1 = Voice.BqX2 = Voice.BqY1 = Voice.BqY2 = 0.0f;
            Y = Sample;
        } else {
            Voice.BqX2 = Voice.BqX1;
            Voice.BqX1 = Sample;
            Voice.BqY2 = Voice.BqY1;
            Voice.BqY1 = Y;
        }
        Sample = Y;
    }

    if (Voice.LpfOn) {
        Sample = Voice.LpfA0 * Sample + Voice.LpfB0 * Voice.LpfY1;
        Voice.LpfY1 = Sample;
    }

    return Sample;
}

void RegisterFilters(CPUState* Cpu) {
#ifdef ADDR_AXSetVoiceLpf
    OsRegister(Cpu, ADDR_AXSetVoiceLpf, AudioVoiceCall<AXSetVoiceLpf>);
#endif
#ifdef ADDR_AXSetVoiceLpfCoefs
    OsRegister(Cpu, ADDR_AXSetVoiceLpfCoefs, AudioVoiceCall<AXSetVoiceLpfCoefs>);
#endif
#ifdef ADDR_AXSetVoiceBiquad
    OsRegister(Cpu, ADDR_AXSetVoiceBiquad, AudioVoiceCall<AXSetVoiceBiquad>);
#endif
#ifdef ADDR_AXSetVoiceBiquadCoefs
    OsRegister(Cpu, ADDR_AXSetVoiceBiquadCoefs, AudioVoiceCall<AXSetVoiceBiquadCoefs>);
#endif
#ifdef ADDR_AXComputeLpfCoefs
    OsRegister(Cpu, ADDR_AXComputeLpfCoefs, AudioVoiceCall<AXComputeLpfCoefs>);
#endif
}

} // namespace SplatPortEngine::Runtime::Cafe::SndCoreDetail
