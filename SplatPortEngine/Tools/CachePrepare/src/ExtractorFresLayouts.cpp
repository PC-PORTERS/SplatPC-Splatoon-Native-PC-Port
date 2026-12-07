#include "CollectorDetail.hpp"

#include <set>

namespace SplatPortEngine::Tools::CachePrepare::Detail {

static uint32_t DefaultDestSelectForFormat(uint32_t Fmt) {
    switch (Fmt & 0x3Fu) {
    case 0u:
    case 2u:
    case 3u:
    case 5u:
    case 6u: return 0x00040405u;
    case 1u:
    case 4u:
    case 7u:
    case 8u:
    case 12u:
    case 13u: return 0x00010405u;
    case 9u:
    case 16u:
    case 17u: return 0x00010205u;
    default: return 0x00010203u;
    }
}

std::vector<FvtxLayout> ExtractFvtxLayouts(std::span<const uint8_t> Fres, const std::vector<size_t>& FvtxOffsets,
                                           const std::vector<uint32_t>& SecondaryUvFormats,
                                           const std::vector<FshaAttrDef>& AttrDefs, uint32_t AttribMask,
                                           const std::array<bool, 256>& VsUses) {
    std::vector<FvtxLayout> Result;
    std::set<std::vector<uint32_t>> Seen;

    for (size_t Pos : FvtxOffsets) {
        const uint8_t NumAttr = Fres[Pos + 4u];
        const size_t Arr = ResolveRel(Fres, Pos + 0x10u);
        if (NumAttr == 0u || NumAttr > 32u || Arr == 0u || Arr + size_t(NumAttr) * 12u > Fres.size()) continue;

        struct FvtxAttr {
            std::string Name;
            uint8_t Buffer{0};
            uint8_t Divisor{0};
            uint16_t Offset{0};
            uint32_t Format{0};
        };
        std::vector<FvtxAttr> FvtxAttrs;
        FvtxAttrs.reserve(NumAttr);
        uint32_t U0Format = 0u;
        for (uint8_t I = 0u; I < NumAttr; ++I) {
            const size_t Entry = Arr + size_t(I) * 12u;
            const size_t NameOff = ResolveRel(Fres, Entry);
            if (NameOff == 0u) continue;
            const uint8_t Buf = Fres[Entry + 4u];
            const uint8_t Div = Fres[Entry + 5u];
            const uint16_t Offset = ReadU16Be(Fres.data() + Entry + 6u);
            const uint32_t Fmt = ReadU32Be(Fres.data() + Entry + 8u);
            if ((Fmt & 0x3Fu) >= 20u || Buf >= 16u) continue;
            std::string AttrName = ReadCstr(Fres, NameOff);
            if (AttrName == "_u0") U0Format = Fmt;
            FvtxAttrs.push_back({std::move(AttrName), Buf, Div, Offset, Fmt});
        }

        const uint32_t PrimaryUvFmt = U0Format != 0u ? U0Format : 0x7u;
        auto AppendLayout = [&](uint32_t MissingUvFmt, uint32_t MissingU3Fmt, bool OverrideU2WithU0 = false) -> bool {
            std::vector<Renderer::Gx2::R700FetchAttribute> Attrs;
            std::vector<uint32_t> Sig;
            bool SynthesizedUv = false;
            bool SynthesizedU23 = false;
            bool OverrodeU2 = false;
            bool SynthesizedU3 = false;
            for (size_t A = 0u; A < AttrDefs.size(); ++A) {
                if (!AttrDefs[A].Valid || (A < 32u && ((AttribMask >> A) & 1u) == 0u)) continue;
                const FvtxAttr* Found = nullptr;
                for (const auto& Candidate : FvtxAttrs) {
                    if (Candidate.Name == AttrDefs[A].Name) {
                        Found = &Candidate;
                        break;
                    }
                }
                Renderer::Gx2::R700FetchAttribute Attr{};
                if (Found) {
                    const uint32_t Fmt =
                        (OverrideU2WithU0 && AttrDefs[A].Name == "_u2" && U0Format != 0u && Found->Format != U0Format)
                            ? U0Format
                            : Found->Format;
                    if (Fmt != Found->Format) OverrodeU2 = true;
                    Attr.Semantic = AttrDefs[A].Semantic;
                    Attr.Buffer = Found->Buffer;
                    Attr.Offset = Found->Offset;
                    Attr.Format = Fmt;
                    Attr.Divisor = Found->Divisor;
                    Attr.Endian = Renderer::Gx2::GetNativeAttribute(Fmt).DefaultEndian;
                    Attr.DestinationSelect = DefaultDestSelectForFormat(Fmt);
                } else if (MissingUvFmt != 0u && VsUses[AttrDefs[A].Semantic] && AttrDefs[A].Name.starts_with("_u") &&
                           AttrDefs[A].Name != "_u0") {
                    const bool IsU1 = AttrDefs[A].Name == "_u1";
                    const uint32_t Fmt =
                        IsU1 ? PrimaryUvFmt
                             : ((AttrDefs[A].Name == "_u3" && MissingU3Fmt != 0u) ? MissingU3Fmt : MissingUvFmt);
                    if (AttrDefs[A].Name == "_u3") SynthesizedU3 = true;
                    if (!IsU1) SynthesizedU23 = true;
                    Attr.Semantic = AttrDefs[A].Semantic;
                    Attr.Format = Fmt;
                    Attr.Endian = Renderer::Gx2::GetNativeAttribute(Fmt).DefaultEndian;
                    Attr.DestinationSelect = DefaultDestSelectForFormat(Fmt);
                    SynthesizedUv = true;
                } else {
                    continue;
                }
                Attrs.push_back(Attr);
                Sig.push_back(Attr.Semantic);
                Sig.push_back(Attr.Format);
                Sig.push_back(Attr.Endian);
                Sig.push_back(Attr.DestinationSelect);
                Sig.push_back(Attr.Buffer >= 16u ? 1u : 0u);
            }
            if (OverrideU2WithU0 && (!OverrodeU2 || !SynthesizedU3)) return false;
            if (!Attrs.empty() && Seen.insert(Sig).second) Result.push_back({std::move(Attrs), SynthesizedUv});
            return SynthesizedU23;
        };

        AppendLayout(0u, 0u);
        if (AppendLayout(PrimaryUvFmt, PrimaryUvFmt)) {
            for (uint32_t FallbackFmt : SecondaryUvFormats) {
                if (FallbackFmt != PrimaryUvFmt) AppendLayout(FallbackFmt, FallbackFmt);
            }
            if (U0Format != 0u) AppendLayout(U0Format, 0x808u, true);
        }
    }
    return Result;
}

} // namespace SplatPortEngine::Tools::CachePrepare::Detail
