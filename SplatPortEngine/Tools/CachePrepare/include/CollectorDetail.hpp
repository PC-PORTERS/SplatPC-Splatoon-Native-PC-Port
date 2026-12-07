#pragma once

#include "Collector.hpp"

namespace SplatPortEngine::Tools::CachePrepare::Detail {

struct ProgramKeys {
    uint64_t ExactKey{0};
    uint64_t ExactBase{0};
    uint64_t CanonKey{0};
    ExactReads Reads{};
};

struct FshaAttrDef {
    std::string Name;
    uint8_t Semantic{0xFFu};
    uint8_t VarType{11u};
    bool Valid{false};
};

struct FvtxLayout {
    std::vector<Renderer::Gx2::R700FetchAttribute> Attrs;
    bool SynthesizedUv{false};
};

ProgramKeys ComputeProgramKeys(std::span<const uint8_t> VsBc, std::span<const uint8_t> PsBc,
                               const std::array<uint32_t, 0x10000>& Regs,
                               const std::vector<Renderer::Gx2::R700FetchAttribute>& Attributes, uint32_t NumAttribs,
                               uint32_t Rect, uint32_t Points);

std::vector<FvtxLayout> ExtractFvtxLayouts(std::span<const uint8_t> Fres, const std::vector<size_t>& FvtxOffsets,
                                           const std::vector<uint32_t>& SecondaryUvFormats,
                                           const std::vector<FshaAttrDef>& AttrDefs, uint32_t AttribMask,
                                           const std::array<bool, 256>& VsUses);

} // namespace SplatPortEngine::Tools::CachePrepare::Detail
