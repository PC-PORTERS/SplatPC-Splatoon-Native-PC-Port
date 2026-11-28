#include "Gx2/ShaderKeyCompute.hpp"
#include "Gx2/Attrib.hpp"
#include "Gx2/ShaderKey.hpp"
#include "Gx2/R700ToGlsl.hpp"

#include <algorithm>
#include <array>

namespace SplatPortEngine::Renderer::Gx2 {

ShaderProgramKeys ComputeShaderKeys(std::span<const uint8_t> VsBc, std::span<const uint8_t> PsBc,
                                    std::span<const uint32_t> Regs, std::span<const R700FetchAttribute> Attributes,
                                    uint32_t NumAttribs, uint32_t Rect, uint32_t Points) {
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

    Out.VsReads = ScanShaderReads(VsBc.data(), static_cast<uint32_t>(VsBc.size()), false);
    Out.PsReads = ScanShaderReads(PsBc.data(), static_cast<uint32_t>(PsBc.size()), true);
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
