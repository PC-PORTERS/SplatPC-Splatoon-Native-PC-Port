#include "Addresses/SndCoreAddrs.hpp"
#include "Cafe/SndCore/SndCoreDetail.hpp"
#include "Core/MemoryAccess.hpp"
#include "Utils/Binary.hpp"

#include <algorithm>

namespace SplatPortEngine::Runtime::Cafe::SndCoreDetail {

uint32_t NextOffset(const AxVoiceState& Voice, uint32_t Pos) {
    const uint32_t FmtAdpcm = static_cast<uint32_t>(VoiceFormat::Adpcm);
    return (Voice.Format == FmtAdpcm && ((Voice.PcmAddr * 2u + Pos) & 15u) == 15u) ? (Pos + 3u) : (Pos + 1u);
}

// Cafe Ex APIs can rebase onto the upcoming stream buffer while the decoder still
// reads the preceding one. Relative offsets wrap, so add in guest address units
// before widening for host bounds checks.
uint32_t SampleAddress(const AxVoiceState& Voice, uint32_t Pos) {
    if (Voice.Format == static_cast<uint32_t>(VoiceFormat::Adpcm)) {
        return (Voice.PcmAddr * 2u + Pos) >> 1;
    }
    const uint32_t Stride = Voice.Format == static_cast<uint32_t>(VoiceFormat::Pcm16) ? 2u : 1u;
    return Voice.PcmAddr + Pos * Stride;
}

float DecodeAdpcm(const AxVoiceState& Voice, uint32_t Pos, int16_t& Hist1, int16_t& Hist2, uint16_t& Predictor) {
    const uint64_t Address = SampleAddress(Voice, Pos);
    if (!AudioBytes(Address, 1u)) return 0.0f;

    uint8_t* Mem = GuestMemory();
    if (((Voice.PcmAddr * 2u + Pos) & 15u) == 2u) {
        if (!AudioBytes(Address - 1u, 1u)) return 0.0f;
        Predictor = Mem[Address - 1u];
    }

    const uint8_t Packed = Mem[Address];
    int Nibble = (Pos & 1u) ? (Packed & 15) : (Packed >> 4);
    if (Nibble & 8) Nibble -= 16;

    const unsigned Coefficient = (Predictor >> 4) & 7u;
    const int64_t Predicted = int64_t(Voice.AdpcmCoefs[Coefficient * 2u]) * Hist1 +
                              int64_t(Voice.AdpcmCoefs[Coefficient * 2u + 1u]) * Hist2 + 1024;
    const int64_t Raw = int64_t(Nibble) * (int64_t(1) << (Predictor & 15u)) + (Predicted >> 11);
    const int16_t Value = static_cast<int16_t>(std::clamp<int64_t>(Raw, -32768, 32767));

    Hist2 = Hist1;
    Hist1 = Value;
    return static_cast<float>(Value) / 32768.0f;
}

static float ReadPcmSample(uint32_t Format, uint64_t Address) {
    uint8_t* Mem = GuestMemory();
    if (Format == static_cast<uint32_t>(VoiceFormat::Pcm16) && AudioBytes(Address, 2u)) {
        const int16_t Raw = static_cast<int16_t>(Utils::ReadBe16(Mem + Address));
        return static_cast<float>(Raw) / 32768.0f;
    }
    if (Format == static_cast<uint32_t>(VoiceFormat::Pcm8) && AudioBytes(Address, 1u)) {
        return static_cast<float>(static_cast<int8_t>(Mem[Address])) / 128.0f;
    }
    return 0.0f;
}

float SampleAt(AxVoiceState& Voice) {
    const uint32_t Pos = Voice.PosInt.load();
    if (Voice.Format == static_cast<uint32_t>(VoiceFormat::Adpcm)) {
        if (!Voice.AdpcmSampleValid) {
            Voice.AdpcmSample = DecodeAdpcm(Voice, Pos, Voice.AdpcmHist1, Voice.AdpcmHist2, Voice.AdpcmPredScale);
            Voice.AdpcmSampleValid = true;
        }
        return Voice.AdpcmSample;
    }
    return ReadPcmSample(Voice.Format, SampleAddress(Voice, Pos));
}

float NextSample(AxVoiceState& Voice, float Current) {
    const uint32_t CurPos = Voice.PosInt.load();
    uint32_t Next = NextOffset(Voice, CurPos);
    int16_t Hist1 = Voice.AdpcmHist1;
    int16_t Hist2 = Voice.AdpcmHist2;
    uint16_t Predictor = Voice.AdpcmPredScale;

    if (CurPos == Voice.EndOffs) {
        if (!Voice.Loop) return Current;
        Next = Voice.LoopOffs;
        if (!Voice.Type) {
            Hist1 = Voice.AdpcmLoopHist1;
            Hist2 = Voice.AdpcmLoopHist2;
        }
        Predictor = Voice.AdpcmLoopPredScale;
    }

    if (Voice.Format == static_cast<uint32_t>(VoiceFormat::Adpcm)) {
        return DecodeAdpcm(Voice, Next, Hist1, Hist2, Predictor);
    }
    return ReadPcmSample(Voice.Format, SampleAddress(Voice, Next));
}

void AdvanceSample(AxVoiceState& Voice) {
    // Decode skipped source samples as well so ratios > 1 preserve ADPCM history.
    if (Voice.Format == static_cast<uint32_t>(VoiceFormat::Adpcm)) (void)SampleAt(Voice);

    uint32_t Next = NextOffset(Voice, Voice.PosInt.load());
    if (Voice.PosInt.load() == Voice.EndOffs) {
        if (!Voice.Loop) {
            Voice.Playing = false;
            return;
        }
        Next = Voice.LoopOffs;
        ++Voice.LoopCount;
        if (!Voice.Type) {
            Voice.AdpcmHist1 = Voice.AdpcmLoopHist1;
            Voice.AdpcmHist2 = Voice.AdpcmLoopHist2;
        }
        Voice.AdpcmPredScale = Voice.AdpcmLoopPredScale;
    }

    Voice.PosInt = Next;
    Voice.AdpcmSampleValid = false;
}

// DSP stream header (0x60 bytes), requested sample count, and output PCM16 buffer.
// Supports the title's stream seek helper reconstructing decoder history.
static void AXDecodeAdpcmData(CPUState* Cpu) {
    const uint32_t Data = Arg(Cpu, 0);
    const uint32_t Header = Arg(Cpu, 1);
    const uint32_t Count = Arg(Cpu, 2);
    const uint32_t Output = Arg(Cpu, 3);
    Ret(Cpu) = 0u;
    if (!Data || !Header || !Output || !Count || !AudioBytes(Header, 0x4Au) ||
        !AudioBytes(Output, uint64_t(Count) * 2u)) {
        return;
    }

    const uint32_t Samples = Read32(Cpu->mem, Header);
    const uint32_t Nibbles = Read32(Cpu->mem, Header + 4u);
    const uint64_t Expected = uint64_t(Samples / 14u) * 16u + (Samples % 14u ? Samples % 14u + 2u : 0u);
    if (!Samples || Expected != Nibbles || Read16(Cpu->mem, Header + 12u) > 1u ||
        Read16(Cpu->mem, Header + 14u) != 0u) {
        return;
    }

    AxVoiceState Voice;
    Voice.PcmAddr = Data;
    Voice.Format = static_cast<uint32_t>(VoiceFormat::Adpcm);
    Voice.Loop = Read16(Cpu->mem, Header + 12u) != 0u;
    Voice.LoopOffs = Read32(Cpu->mem, Header + 16u);
    Voice.EndOffs = Read32(Cpu->mem, Header + 20u);
    uint32_t Pos = Read32(Cpu->mem, Header + 24u);
    if (Voice.LoopOffs > Voice.EndOffs || Pos > Voice.EndOffs ||
        !AudioBytes(uint64_t(Data) + (Voice.EndOffs >> 1), 1u)) {
        return;
    }

    for (unsigned I = 0; I < 16u; ++I) {
        Voice.AdpcmCoefs[I] = static_cast<int16_t>(Read16(Cpu->mem, Header + 0x1Cu + I * 2u));
    }
    Voice.AdpcmPredScale = Read16(Cpu->mem, Header + 0x3Eu);
    Voice.AdpcmHist1 = static_cast<int16_t>(Read16(Cpu->mem, Header + 0x40u));
    Voice.AdpcmHist2 = static_cast<int16_t>(Read16(Cpu->mem, Header + 0x42u));
    Voice.AdpcmLoopPredScale = Read16(Cpu->mem, Header + 0x44u);
    Voice.AdpcmLoopHist1 = static_cast<int16_t>(Read16(Cpu->mem, Header + 0x46u));
    Voice.AdpcmLoopHist2 = static_cast<int16_t>(Read16(Cpu->mem, Header + 0x48u));

    uint32_t Decoded = 0;
    while (Decoded < Count) {
        if ((Pos & 15u) == 0u) Pos += 2u;
        if (Pos > Voice.EndOffs) break;
        const float Sample = DecodeAdpcm(Voice, Pos, Voice.AdpcmHist1, Voice.AdpcmHist2, Voice.AdpcmPredScale);
        Write16(Cpu->mem, Output + Decoded * 2u, static_cast<uint16_t>(static_cast<int16_t>(Sample * 32768.0f)));
        ++Decoded;
        Pos = NextOffset(Voice, Pos);
        if (Pos > Voice.EndOffs && Voice.Loop) {
            Pos = Voice.LoopOffs;
            Voice.AdpcmHist1 = Voice.AdpcmLoopHist1;
            Voice.AdpcmHist2 = Voice.AdpcmLoopHist2;
            Voice.AdpcmPredScale = Voice.AdpcmLoopPredScale;
        }
    }
    Ret(Cpu) = Decoded;
}

void RegisterAdpcm(CPUState* Cpu) {
#ifdef ADDR_AXDecodeAdpcmData
    OsRegister(Cpu, ADDR_AXDecodeAdpcmData, AudioVoiceCall<AXDecodeAdpcmData>);
#endif
}

} // namespace SplatPortEngine::Runtime::Cafe::SndCoreDetail
