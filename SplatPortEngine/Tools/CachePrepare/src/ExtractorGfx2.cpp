#include "ExtractorGfx2Detail.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <memory>
#include <set>

namespace SplatPortEngine::Tools::CachePrepare {

void ExtractGfx2Shaders(std::span<const uint8_t> Data, std::string_view NameHint, AotCollector& Collector) {
    const bool IsLayout =
        NameHint.find("lyt_") != std::string_view::npos || NameHint.find("font_") != std::string_view::npos;
    const bool IsParticle = NameHint.find("Particle") != std::string_view::npos;
    const bool IsLayoutOrParticle = IsLayout || IsParticle || NameHint.find(".bgsh") != std::string_view::npos;

    for (size_t Pos = 0u; Pos + 32u <= Data.size();) {
        if (std::memcmp(Data.data() + Pos, "Gfx2", 4u) != 0 || ReadU32Be(Data.data() + Pos + 4u) != 32u) {
            ++Pos;
            continue;
        }
        const size_t Gfx2Pos = Pos;
        std::vector<Detail::Gfx2Vs> Vss;
        std::vector<Detail::Gfx2Ps> Pss;
        const size_t Off = Detail::ParseGfx2BlockContainer(Data, Pos + 32u, IsParticle, Vss, Pss);

        const Detail::Gfx2Ps* FallbackPs = nullptr;
        for (auto It = Pss.rbegin(); It != Pss.rend(); ++It) {
            if (It->Valid) {
                FallbackPs = &*It;
                break;
            }
        }
        const Detail::Gfx2Vs* FallbackVs = nullptr;
        for (auto It = Vss.rbegin(); It != Vss.rend(); ++It) {
            if (It->Valid) {
                FallbackVs = &*It;
                break;
            }
        }

        auto SubmitPair = [&](const Detail::Gfx2Vs& Vs, const Detail::Gfx2Ps& Ps) {
            auto RegsPtr = std::make_unique<std::array<uint32_t, 0x10000>>();
            auto& Regs = *RegsPtr;
            Regs[0xA206u] = 0x43Fu;
            InitDefaultTextureRegisters(Regs);
            Renderer::Gx2::ExtractShaderRegisters(Regs.data(), Vs.Desc.data(), false);
            Renderer::Gx2::ExtractShaderRegisters(Regs.data(), Ps.Desc.data(), true);
            for (const auto& [Loc, Vtype] : Vs.Samplers) SetSamplerRegisters(Regs, 0xE460u, Loc, Vtype);
            for (const auto& [Loc, Vtype] : Ps.Samplers) SetSamplerRegisters(Regs, 0xE000u, Loc, Vtype);
            if (Vs.HasStreamout) Regs[0xA2ACu] = 1u;

            auto SubmitLayout = [&](const std::vector<Renderer::Gx2::R700FetchAttribute>& Attrs, uint32_t Pts) {
                auto SubmitWithRegs = [&](const std::array<uint32_t, 0x10000>& R, bool AllowRects) {
                    PretranslatedVs CachedVs{};
                    static constexpr uint32_t Alphas[] = {0u, 0xCu, 0xFu};
                    const size_t NAlphas = IsLayout ? 3u : (IsParticle ? 2u : 1u);
                    auto RcopyPtr = std::make_unique<std::array<uint32_t, 0x10000>>(R);
                    auto& Rcopy = *RcopyPtr;
                    for (size_t Ai = 0u; Ai < NAlphas; ++Ai) {
                        Rcopy[0xA104u] = Alphas[Ai];
                        Collector.SubmitProgram(Vs.Bytecode, Ps.Bytecode, Rcopy, Attrs,
                                                static_cast<uint32_t>(Attrs.size()), 0u, Pts, "Gfx2", NameHint,
                                                &CachedVs);
                        if (AllowRects && Alphas[Ai] == 0u && IsLayoutOrParticle) {
                            if (!IsParticle) {
                                Collector.SubmitProgram(Vs.Bytecode, Ps.Bytecode, Rcopy, Attrs,
                                                        static_cast<uint32_t>(Attrs.size()), 1u, Pts, "Gfx2", NameHint);
                            }
                            Collector.SubmitProgram(Vs.Bytecode, Ps.Bytecode, Rcopy, Attrs,
                                                    static_cast<uint32_t>(Attrs.size()), 2u, Pts, "Gfx2", NameHint);
                        }
                    }
                };
                SubmitWithRegs(Regs, true);
                if (IsParticle && Vs.HasVs12Shadow) {
                    auto R1dPtr = std::make_unique<std::array<uint32_t, 0x10000>>(Regs);
                    auto& R1d = *R1dPtr;
                    R1d[0xE460u + 12u * 7u] &= ~7u;
                    SubmitWithRegs(R1d, true);
                }
                if (NameHint.find("lyt_") != std::string_view::npos) {
                    auto R1dPtr = std::make_unique<std::array<uint32_t, 0x10000>>(Regs);
                    auto& R1d = *R1dPtr;
                    SetSamplerRegisters(R1d, 0xE000u, 0u, 0u);
                    SubmitWithRegs(R1d, false);
                }
            };

            ++Collector.Stats.Gfx2Pairs;
            const uint32_t Pts = Vs.HasStreamout ? 1u : 0u;
            if (!Vs.RankedAttributes.empty()) SubmitLayout(Vs.RankedAttributes, Pts);
            if (Vs.RankedAttributes.empty() || !IsParticle) SubmitLayout(Vs.Attributes, Pts);
            if (NameHint.find("font_") != std::string_view::npos && Vs.Attributes.size() == 3u) {
                std::vector<Renderer::Gx2::R700FetchAttribute> FontAttrs;
                FontAttrs.push_back(Vs.Attributes[2]);
                auto Color = Vs.Attributes[0];
                Color.Format = 0xAu;
                Color.Endian = Renderer::Gx2::GetNativeAttribute(0xAu).DefaultEndian;
                Color.DestinationSelect = 0x00010203u;
                FontAttrs.push_back(Color);
                FontAttrs.push_back(Vs.Attributes[1]);
                SubmitLayout(FontAttrs, Pts);
            } else if (IsLayout && Vs.Attributes.size() == 1u && Vs.Attributes[0].Format == 0x811u) {
                auto F2 = Vs.Attributes;
                if (VarTypeToFetch(9u, F2[0].Semantic, F2[0])) SubmitLayout(F2, Pts);
            }
        };

        std::set<std::pair<uint32_t, uint32_t>> EmtrPairs;
        if (IsParticle && Gfx2Pos >= 32u && std::memcmp(Data.data(), "EFTB", 4u) == 0) {
            for (size_t Ep = 0u; Ep + 32u <= Gfx2Pos; Ep += 4u) {
                if (std::memcmp(Data.data() + Ep, "EMTR", 4u) != 0) continue;
                const uint32_t Sz = ReadU32Be(Data.data() + Ep + 4u);
                const uint32_t H4 = ReadU32Be(Data.data() + Ep + 16u);
                const uint32_t EndOff = (H4 != 0xFFFFFFFFu && H4 <= Sz) ? H4 : Sz;
                if (EndOff >= 0x128u && Ep + EndOff <= Gfx2Pos) {
                    const size_t St = Ep + EndOff - 0x128u;
                    for (int K = 0; K < 3; ++K) {
                        const uint32_t Vi = ReadU32Be(Data.data() + St + size_t(K) * 8u);
                        const uint32_t Pi = ReadU32Be(Data.data() + St + size_t(K) * 8u + 4u);
                        if (Vi < Vss.size() && Pi < Pss.size()) EmtrPairs.emplace(Vi, Pi);
                    }
                }
            }
        }

        if (!EmtrPairs.empty()) {
            std::vector<bool> VsCovered(Vss.size(), false);
            std::vector<bool> PsCovered(Pss.size(), false);
            for (const auto& [Vi, Pi] : EmtrPairs) {
                if (!Vss[Vi].Valid || !Pss[Pi].Valid) continue;
                VsCovered[Vi] = true;
                PsCovered[Pi] = true;
                SubmitPair(Vss[Vi], Pss[Pi]);
            }
            for (size_t I = 0u; I < Vss.size(); ++I) {
                if (!VsCovered[I] && Vss[I].Valid && FallbackPs) SubmitPair(Vss[I], *FallbackPs);
            }
            for (size_t I = 0u; I < Pss.size(); ++I) {
                if (!PsCovered[I] && Pss[I].Valid && FallbackVs) SubmitPair(*FallbackVs, Pss[I]);
            }
        } else {
            const size_t Total = std::max(Vss.size(), Pss.size());
            for (size_t I = 0u; I < Total; ++I) {
                const Detail::Gfx2Vs* Vs = (I < Vss.size() && Vss[I].Valid) ? &Vss[I] : FallbackVs;
                const Detail::Gfx2Ps* Ps = (I < Pss.size() && Pss[I].Valid) ? &Pss[I] : FallbackPs;
                if (Vs && Ps) SubmitPair(*Vs, *Ps);
            }
        }
        Pos = Off;
    }
}

} // namespace SplatPortEngine::Tools::CachePrepare
