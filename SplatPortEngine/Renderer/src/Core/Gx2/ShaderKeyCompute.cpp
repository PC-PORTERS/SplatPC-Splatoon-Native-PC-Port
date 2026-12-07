#include "Gx2/ShaderKeyCompute.hpp"
#include "Gx2/Perf.hpp"
#include "Gx2/Attrib.hpp"
#include "Gx2/ShaderKey.hpp"
#include "Standalone.h"
#include "Cafe/HW/Latte/Core/LatteConst.h"
#include "Cafe/HW/Latte/Core/LatteShaderAssembly.h"
#include "Utils/Binary.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <unordered_map>

namespace SplatPortEngine::Renderer::Gx2 {

namespace Detail {

using Utils::ReadLe32;

R700TranslationReads ScanShaderReads(const uint8_t* Data, uint32_t Size, bool IsPixel) {
    R700TranslationReads Reads{};
    if (!Data || Size == 0u || (Size & 7u) != 0u) return Reads;
    struct CachedScan {
        const uint8_t* Ptr{nullptr};
        uint32_t Size{0};
        uint64_t Head{0};
        uint64_t Tail{0};
        R700TranslationReads Reads{};
    };
    static thread_local std::array<CachedScan, 512> Cache{};
    uint64_t Head = 0u, Tail = 0u;
    std::memcpy(&Head, Data, 8u);
    std::memcpy(&Tail, Data + Size - 8u, 8u);
    const size_t SlotIdx =
        (size_t(Head) ^ size_t(Size) ^ (IsPixel ? 0x100u : 0u) ^ (uintptr_t(Data) >> 4)) & (Cache.size() - 1u);
    auto& Slot = Cache[SlotIdx];
    if (Slot.Ptr == Data && Slot.Size == Size && Slot.Head == Head && Slot.Tail == Tail) return Slot.Reads;
    const uint32_t CfCount = Size / 8u;
    bool EndOfProgram = false;
    for (uint32_t I = 0u; I < CfCount; ++I) {
        const uint32_t CfWord0 = ReadLe32(Data, uint64_t(I) * 8u);
        const uint32_t CfWord1 = ReadLe32(Data, uint64_t(I) * 8u + 4u);
        const uint32_t CfInst = (CfWord1 >> 23) & 0x7Fu;
        if (CfInst < 0x40u) {
            EndOfProgram = ((CfWord1 >> 21) & 1u) != 0u;
            if (!IsPixel && (CfInst == GPU7_CF_INST_EXPORT || CfInst == GPU7_CF_INST_EXPORT_DONE)) {
                const uint32_t EdType = (CfWord0 >> 13) & 3u;
                const uint32_t Base = CfWord0 & 0x1FFFu;
                const uint32_t Burst = (CfWord1 >> 17) & 0xFu;
                if (EdType == 2u && Base < 32u) {
                    const uint32_t EndParam = std::min(31u, Base + Burst);
                    for (uint32_t P = Base; P <= EndParam; ++P) Reads.VsParameterMask |= 1u << P;
                }
            } else if (CfInst == GPU7_CF_INST_TEX) {
                const uint32_t Addr = CfWord0;
                uint32_t Count = (CfWord1 >> 10) & 7u;
                if (((CfWord1 >> 19) & 1u) != 0u) Count |= 0x8u;
                ++Count;
                for (uint32_t K = 0u; K < Count; ++K) {
                    const uint64_t TexOff = uint64_t(Addr) * 8ull + uint64_t(K) * 16ull;
                    if (TexOff + 16ull > Size) return R700TranslationReads{};
                    const uint32_t Word0 = ReadLe32(Data, TexOff);
                    const uint32_t Op = Word0 & 0x1Fu;
                    if (Op == GPU7_TEX_INST_SAMPLE || Op == GPU7_TEX_INST_SAMPLE_L || Op == GPU7_TEX_INST_SAMPLE_LB ||
                        Op == GPU7_TEX_INST_SAMPLE_LZ || Op == GPU7_TEX_INST_SAMPLE_C ||
                        Op == GPU7_TEX_INST_SAMPLE_C_L || Op == GPU7_TEX_INST_SAMPLE_C_LZ ||
                        Op == GPU7_TEX_INST_FETCH4 || Op == GPU7_TEX_INST_SAMPLE_G || Op == GPU7_TEX_INST_LD ||
                        Op == GPU7_TEX_INST_GET_COMP_TEX_LOD || Op == GPU7_TEX_INST_GET_TEXTURE_RESINFO) {
                        const uint32_t Unit = (Word0 >> 8) & 0xFFu;
                        if (Unit < LATTE_NUM_MAX_TEX_UNITS && Unit < 32u) Reads.TextureUnitMask |= 1u << Unit;
                    }
                }
            }
            if (EndOfProgram) break;
        }
    }
    Reads.Valid = EndOfProgram;
    Slot = {Data, Size, Head, Tail, Reads};
    return Reads;
}

} // namespace Detail

ShaderProgramKeys ComputeShaderKeys(std::span<const uint8_t> VsBc, std::span<const uint8_t> PsBc,
                                    std::span<const uint32_t> Regs, std::span<const R700FetchAttribute> Attributes,
                                    uint32_t NumAttribs, uint32_t Rect, uint32_t Points) {
    PerfScope Scope(PerfSlot::ShaderKey);
    ShaderProgramKeys Out;
    std::array<uint32_t, ExactKeyRegisterCount> Words{};
    for (unsigned I = 0u; I < ExactKeyRegisterCount; ++I) Words[I] = Regs[ExactKeyRegisters[I]];

    const uint32_t PsInputs = std::min<uint32_t>(Regs[0xA1B3u] & 0x3Fu, 32u);
    constexpr unsigned PsInputWord = ExactWordIndex(0xA191u);
    std::fill(Words.begin() + PsInputWord + PsInputs, Words.begin() + PsInputWord + 32u, 0u);

    std::array<uint32_t, 36> TextureBits{};
    unsigned T = 0u;
    for (unsigned Base : TranslatorTextureBases) {
        for (unsigned Slot = 0u; Slot < 18u; ++Slot) {
            TextureBits[T++] = (Regs[Base + Slot * 7u] & 7u) | (((Regs[Base + Slot * 7u + 4u] >> 8) & 3u) << 3);
        }
    }

    KeyHash FetchHashBuilder;
    for (const auto& A : Attributes) {
        const uint32_t Data[] = {A.Semantic,
                                 A.Buffer,
                                 A.Offset,
                                 A.Format,
                                 A.Divisor,
                                 A.Endian,
                                 A.DestinationSelect,
                                 unsigned(A.PerInstance)};
        FetchHashBuilder.Add(Data, sizeof(Data));
    }
    const uint64_t FetchHash = FetchHashBuilder.Finish();

    KeyHash H;
    H.Add(&ExactKeyTag, sizeof(ExactKeyTag));
    H.Add(VsBc.data(), VsBc.size());
    H.Add(PsBc.data(), PsBc.size());
    H.Add(&Rect, sizeof(Rect));
    H.Add(&Points, sizeof(Points));
    const KeyHash CanonBase = H;
    H.Add(&NumAttribs, sizeof(NumAttribs));

    KeyHash BaseHash = H;
    for (unsigned I = 0u; I < ExactKeyRegisterCount; ++I) {
        if (I < ExactWordIndex(0xA185u) || I > ExactWordIndex(0xA18Eu)) BaseHash.Add(&Words[I], 4u);
    }
    BaseHash.Add(&FetchHash, sizeof(FetchHash));
    Out.ExactBase = BaseHash.Finish();

    Out.VsReads = Detail::ScanShaderReads(VsBc.data(), static_cast<uint32_t>(VsBc.size()), false);
    Out.PsReads = Detail::ScanShaderReads(PsBc.data(), static_cast<uint32_t>(PsBc.size()), true);
    uint32_t Known = 0u;
    if (Out.VsReads.Valid && Out.PsReads.Valid) {
        Known = 1u;
        for (unsigned K = 0u; K < 10u; ++K) {
            if (K >= 8u || ((Out.VsReads.VsParameterMask >> (K * 4u)) & 0xFu) == 0u) {
                Words[ExactWordIndex(0xA185u + K)] = 0u;
            }
        }
        for (unsigned Slot = 0u; Slot < 18u; ++Slot) {
            if (((Out.PsReads.TextureUnitMask >> Slot) & 1u) == 0u) TextureBits[Slot] = 0u;
            if (((Out.VsReads.TextureUnitMask >> Slot) & 1u) == 0u) TextureBits[18u + Slot] = 0u;
        }
    }

    H.Add(&Out.ExactBase, sizeof(Out.ExactBase));
    H.Add(&Known, sizeof(Known));
    H.Add(Words.data() + ExactWordIndex(0xA185u), 10u * 4u);
    H.Add(TextureBits.data(), sizeof(TextureBits));
    Out.ExactKey = H.Finish();

    KeyHash Canon = CanonBase;
    HashCanonicalState(Canon, Words.data(), TextureBits.data(), &Attributes,
                       [](uint32_t Fmt) { return GetNativeAttribute(Fmt).DefaultEndian; });
    Out.CanonKey = Canon.Finish();
    return Out;
}

} // namespace SplatPortEngine::Renderer::Gx2
