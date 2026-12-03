#include "ExtractorGfx2Detail.hpp"

#include <algorithm>
#include <cstring>

namespace SplatPortEngine::Tools::CachePrepare::Detail {

static int ParticleAttrRank(std::string_view Name) {
    static constexpr std::string_view Order[] = {
        "sysPosAttr",
        "sysNormalAttr",
        "sysTangentAttr",
        "sysVertexColor0Attr",
        "sysTexCoordAttr",
        "sysLocalPosAttr",
        "sysLocalVecAttr",
        "sysLocalDiffAttr",
        "sysScaleAttr",
        "sysRandomAttr",
        "sysInitRotateAttr",
        "sysColor0Attr",
        "sysColor1Attr",
        "sysEmtMat0Attr",
        "sysEmtMat1Attr",
        "sysEmtMat2Attr",
        "sysEmtRTMat0Attr",
        "sysEmtRTMat1Attr",
        "sysEmtRTMat2Attr",
        "sysInPos",
        "sysInVec",
        "sysEmitterPluginAttr0",
        "sysEmitterPluginAttr1",
        "sysEmitterPluginAttr2",
        "sysEmitterPluginAttr3",
        "sysEmitterPluginAttr4",
    };
    for (int I = 0; I < int(std::size(Order)); ++I) {
        if (Name == Order[I]) return I;
    }
    return 1000;
}

size_t ParseGfx2BlockContainer(std::span<const uint8_t> Data, size_t Off, bool IsParticle, std::vector<Gfx2Vs>& Vss,
                               std::vector<Gfx2Ps>& Pss) {
    Gfx2Vs CurVs{};
    Gfx2Ps CurPs{};

    while (Off + 32u <= Data.size() && std::memcmp(Data.data() + Off, "BLK{", 4u) == 0) {
        const uint32_t Bsz = ReadU32Be(Data.data() + Off + 4u);
        const uint32_t Btype = ReadU32Be(Data.data() + Off + 16u);
        const uint32_t Dlen = ReadU32Be(Data.data() + Off + 20u);
        if (Off + Bsz + Dlen > Data.size()) break;
        const auto Payload = Data.subspan(Off + Bsz, Dlen);
        if (Btype == 3u && Payload.size() >= 0x134u) {
            CurVs = Gfx2Vs{};
            if (ReadU32Be(Payload.data() + 0xD8u) == 2u) {
                CurVs.SkipGs = true;
            } else {
                std::memcpy(CurVs.Desc.data(), Payload.data(), 0x134u);
                CurVs.HasStreamout = ReadU32Be(Payload.data() + 0x110u) != 0u;
                const uint32_t SvC = ReadU32Be(Payload.data() + 0xFCu);
                const uint32_t SvP = ReadU32Be(Payload.data() + 0x100u) & 0xFFFFFu;
                if (SvP + size_t(SvC) * 12u <= Payload.size()) {
                    for (uint32_t S = 0u; S < SvC; ++S) {
                        const uint32_t Vtype = ReadU32Be(Payload.data() + SvP + size_t(S) * 12u + 4u);
                        const uint32_t Loc = ReadU32Be(Payload.data() + SvP + size_t(S) * 12u + 8u);
                        CurVs.Samplers.emplace_back(Loc, Vtype);
                        if (Loc == 12u && Vtype == 6u) CurVs.HasVs12Shadow = true;
                    }
                }
                const uint32_t AvC = ReadU32Be(Payload.data() + 0x104u);
                const uint32_t AvP = ReadU32Be(Payload.data() + 0x108u) & 0xFFFFFu;
                if (AvP + size_t(AvC) * 16u <= Payload.size()) {
                    struct RankedAttr {
                        int Rank;
                        Renderer::Gx2::R700FetchAttribute Attr;
                    };
                    std::vector<RankedAttr> Ranked;
                    if (IsParticle) Ranked.reserve(AvC);
                    for (uint32_t A = 0u; A < AvC; ++A) {
                        const uint32_t NameOff = ReadU32Be(Payload.data() + AvP + size_t(A) * 16u) & 0xFFFFFu;
                        const uint32_t Vtype = ReadU32Be(Payload.data() + AvP + size_t(A) * 16u + 4u);
                        const uint32_t Loc = ReadU32Be(Payload.data() + AvP + size_t(A) * 16u + 12u);
                        Renderer::Gx2::R700FetchAttribute Fa;
                        if (VarTypeToFetch(Vtype, Loc, Fa)) {
                            CurVs.Attributes.push_back(Fa);
                            if (IsParticle) {
                                const std::string AttrName =
                                    NameOff < Payload.size() ? ReadCstr(Payload, NameOff) : std::string{};
                                if (AttrName == "sysInPos" || AttrName == "sysInVec") Fa.Endian = 0u;
                                Ranked.push_back({ParticleAttrRank(AttrName), Fa});
                            }
                        }
                    }
                    if (IsParticle && !Ranked.empty()) {
                        std::stable_sort(Ranked.begin(), Ranked.end(),
                                         [](const RankedAttr& A, const RankedAttr& B) { return A.Rank < B.Rank; });
                        CurVs.RankedAttributes.reserve(Ranked.size());
                        for (const auto& Item : Ranked) CurVs.RankedAttributes.push_back(Item.Attr);
                    }
                }
            }

        } else if (Btype == 5u) {
            if (!CurVs.SkipGs) {
                CurVs.Bytecode = Payload;
                CurVs.Valid = true;
            }
            Vss.push_back(std::move(CurVs));
            CurVs = Gfx2Vs{};

        } else if (Btype == 6u && Payload.size() >= 0xE8u) {
            CurPs = Gfx2Ps{};
            std::memcpy(CurPs.Desc.data(), Payload.data(), 0xE8u);
            const uint32_t SvC = ReadU32Be(Payload.data() + 0xD0u);
            const uint32_t SvP = ReadU32Be(Payload.data() + 0xD4u) & 0xFFFFFu;
            if (SvP + size_t(SvC) * 12u <= Payload.size()) {
                for (uint32_t S = 0u; S < SvC; ++S) {
                    CurPs.Samplers.emplace_back(ReadU32Be(Payload.data() + SvP + size_t(S) * 12u + 8u),
                                                ReadU32Be(Payload.data() + SvP + size_t(S) * 12u + 4u));
                }
            }
        } else if (Btype == 7u) {
            CurPs.Bytecode = Payload;
            CurPs.Valid = true;
            Pss.push_back(std::move(CurPs));
            CurPs = Gfx2Ps{};
        }
        Off += Bsz + Dlen;
        if (Btype == 1u) break;
    }
    return Off;
}

} // namespace SplatPortEngine::Tools::CachePrepare::Detail
