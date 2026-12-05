#include "CollectorDetail.hpp"
#include "Gx2/ShaderKey.hpp"

#include <algorithm>
#include <cstring>

namespace SplatPortEngine::Tools::CachePrepare {

void InitDefaultTextureRegisters(std::array<uint32_t, 0x10000>& Regs) {
    for (uint32_t Unit = 0u; Unit < 18u; ++Unit) {
        Regs[0xE000u + Unit * 7u] = (Regs[0xE000u + Unit * 7u] & ~7u) | 1u;
        Regs[0xE460u + Unit * 7u] = (Regs[0xE460u + Unit * 7u] & ~7u) | 1u;
    }
}

void SetSamplerRegisters(std::array<uint32_t, 0x10000>& Regs, uint32_t StageBase, uint32_t Unit,
                         uint32_t SamplerVarType) {
    if (Unit >= 18u) return;
    uint32_t Dim = 1u;
    switch (SamplerVarType) {
    case 0u:
    case 5u: Dim = 0u; break;
    case 2u:
    case 3u:
    case 37u: Dim = 2u; break;
    case 4u:
    case 13u: Dim = 3u; break;
    case 10u:
    case 12u: Dim = 5u; break;
    default: Dim = 1u; break;
    }
    const uint32_t Base = StageBase + Unit * 7u;
    Regs[Base] = (Regs[Base] & ~7u) | (Dim & 7u);
    Regs[Base + 4u] &= ~(3u << 8);
}

bool VarTypeToFetch(uint32_t VarType, uint32_t Semantic, Renderer::Gx2::R700FetchAttribute& Out) {
    Out = {};
    Out.Semantic = Semantic;
    switch (VarType) {
    case 4u:
        Out.Format = 0x806u;
        Out.DestinationSelect = 0x00040405u;
        break;
    case 9u:
        Out.Format = 0x80Du;
        Out.DestinationSelect = 0x00010405u;
        break;
    case 10u:
        Out.Format = 0x811u;
        Out.DestinationSelect = 0x00010205u;
        break;
    case 3u:
        Out.Format = 0x105u;
        Out.DestinationSelect = 0x00040405u;
        break;
    case 15u:
        Out.Format = 0x10Cu;
        Out.DestinationSelect = 0x00010405u;
        break;
    case 16u:
        Out.Format = 0x110u;
        Out.DestinationSelect = 0x00010205u;
        break;
    case 17u:
        Out.Format = 0x112u;
        Out.DestinationSelect = 0x00010203u;
        break;
    default:
        Out.Format = 0x813u;
        Out.DestinationSelect = 0x00010203u;
        break;
    }
    Out.Endian = Renderer::Gx2::GetNativeAttribute(Out.Format).DefaultEndian;
    return true;
}

namespace Detail {

ProgramKeys ComputeProgramKeys(std::span<const uint8_t> VsBc, std::span<const uint8_t> PsBc,
                               const std::array<uint32_t, 0x10000>& Regs,
                               const std::vector<Renderer::Gx2::R700FetchAttribute>& Attributes, uint32_t NumAttribs,
                               uint32_t Rect, uint32_t Points) {
    const auto Keys = Renderer::Gx2::ComputeShaderKeys(VsBc, PsBc, Regs, Attributes, NumAttribs, Rect, Points);
    ProgramKeys Out;
    Out.ExactKey = Keys.ExactKey;
    Out.ExactBase = Keys.ExactBase;
    Out.CanonKey = Keys.CanonKey;
    if (Keys.VsReads.Valid && Keys.PsReads.Valid) {
        Out.Reads =
            ExactReads{Keys.VsReads.VsParameterMask, Keys.VsReads.TextureUnitMask, Keys.PsReads.TextureUnitMask};
    }
    return Out;
}

} // namespace Detail

} // namespace SplatPortEngine::Tools::CachePrepare
