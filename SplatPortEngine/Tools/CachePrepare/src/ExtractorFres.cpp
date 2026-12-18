#include "CollectorDetail.hpp"
#include "Gx2/Pm4State.hpp"
#include "Gx2/ShaderKey.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <memory>
#include <set>

namespace SplatPortEngine::Tools::CachePrepare {

void ExtractFresShaders(std::span<const uint8_t> Data, AotCollector& Collector) {
    std::vector<size_t> FvtxOffsets;
    std::vector<uint32_t> SecondaryUvFormats;
    std::set<uint32_t> SeenUvFmts;
    for (size_t Fpos = 0u; Fpos + 28u <= Data.size(); Fpos += 4u) {
        if (std::memcmp(Data.data() + Fpos, "FVTX", 4u) != 0) continue;
        FvtxOffsets.push_back(Fpos);
        const uint8_t NumAttr = Data[Fpos + 4u];
        const size_t Arr = ResolveRel(Data, Fpos + 0x10u);
        if (NumAttr == 0u || NumAttr > 32u || Arr == 0u || Arr + size_t(NumAttr) * 12u > Data.size()) continue;
        for (uint8_t I = 0u; I < NumAttr; ++I) {
            const size_t Entry = Arr + size_t(I) * 12u;
            const size_t NameOff = ResolveRel(Data, Entry);
            const uint32_t Fmt = ReadU32Be(Data.data() + Entry + 8u);
            if (NameOff == 0u || (Fmt & 0x3Fu) >= 20u) continue;
            const std::string AttrName = ReadCstr(Data, NameOff);
            if (AttrName.starts_with("_u") && AttrName != "_u0" && (Fmt == 0x7u || Fmt == 0x207u || Fmt == 0x808u) &&
                SeenUvFmts.insert(Fmt).second) {
                SecondaryUvFormats.push_back(Fmt);
            }
        }
    }
    if (SecondaryUvFormats.empty()) SecondaryUvFormats.push_back(0x7u);

    for (size_t Pos = 0u; Pos + 8u <= Data.size();) {
        if (std::memcmp(Data.data() + Pos, "FSHA\x03\x05\x00\x04", 8u) != 0) {
            ++Pos;
            continue;
        }
        const size_t MdOff = ResolveRel(Data, Pos + 0x2Cu);
        if (MdOff != 0u && MdOff + 8u <= Data.size()) {
            const uint32_t ModelCount = ReadU32Be(Data.data() + MdOff + 4u);
            for (uint32_t M = 0u; M < ModelCount; ++M) {
                const size_t Epos = MdOff + 24u + size_t(M) * 16u;
                if (Epos + 16u > Data.size()) break;
                const size_t Mpos = ResolveRel(Data, Epos + 12u);
                if (Mpos == 0u || Mpos + 0x60u > Data.size()) continue;
                ++Collector.Stats.FshaModels;

                const uint8_t NumAttribs = Data[Mpos + 0x08u];
                const uint8_t NumSamplers = Data[Mpos + 0x09u];
                const uint16_t NumProgs = ReadU16Be(Data.data() + Mpos + 0x06u);

                std::vector<Detail::FshaAttrDef> AttrDefs(NumAttribs);
                const size_t Aarr = ResolveRel(Data, Mpos + 0x3Cu);
                const size_t Adict = ResolveRel(Data, Mpos + 0x40u);
                if (Aarr != 0u && Adict != 0u && NumAttribs > 0u) {
                    for (uint8_t A = 0u; A < NumAttribs; ++A) {
                        const size_t De = Adict + 24u + size_t(A) * 16u;
                        if (De + 16u > Data.size() || Aarr + size_t(A) * 4u + 4u > Data.size()) break;
                        const size_t Noff = ResolveRel(Data, De + 8u);
                        if (Noff == 0u) continue;
                        const size_t Ptr = ResolveRel(Data, De + 12u);
                        const size_t Idx =
                            (Ptr >= Aarr && Ptr < Aarr + size_t(NumAttribs) * 4u && ((Ptr - Aarr) % 4u) == 0u)
                                ? (Ptr - Aarr) / 4u
                                : size_t(A);
                        if (Idx < NumAttribs) {
                            AttrDefs[Idx] = {ReadCstr(Data, Noff), Data[Aarr + Idx * 4u + 3u],
                                             Data[Aarr + Idx * 4u + 1u], true};
                        }
                    }
                }

                std::vector<uint8_t> SamplerTypes(NumSamplers, 1u);
                std::vector<std::string> SamplerNames(NumSamplers);
                const size_t Sarr = ResolveRel(Data, Mpos + 0x44u);
                const size_t Sdict = ResolveRel(Data, Mpos + 0x48u);
                if (Sarr != 0u && Sarr + size_t(NumSamplers) * 8u <= Data.size()) {
                    for (uint8_t S = 0u; S < NumSamplers; ++S) SamplerTypes[S] = Data[Sarr + size_t(S) * 8u + 1u];
                }
                if (Sarr != 0u && Sdict != 0u && Sdict + 8u <= Data.size()) {
                    const uint32_t Sc = ReadU32Be(Data.data() + Sdict + 4u);
                    for (uint32_t S = 0u; S < Sc && S < NumSamplers; ++S) {
                        const size_t De = Sdict + 24u + size_t(S) * 16u;
                        if (De + 16u > Data.size()) break;
                        const size_t Noff = ResolveRel(Data, De + 8u);
                        if (Noff == 0u) continue;
                        const size_t Ptr = ResolveRel(Data, De + 12u);
                        const size_t Idx =
                            (Ptr >= Sarr && Ptr < Sarr + size_t(NumSamplers) * 8u && ((Ptr - Sarr) % 8u) == 0u)
                                ? (Ptr - Sarr) / 8u
                                : size_t(S);
                        if (Idx < NumSamplers) SamplerNames[Idx] = ReadCstr(Data, Noff);
                    }
                }

                const size_t Parr = ResolveRel(Data, Mpos + 0x58u);
                if (Parr == 0u) continue;
                for (uint16_t P = 0u; P < NumProgs; ++P) {
                    const size_t Pp = Parr + size_t(P) * 0x4Cu;
                    if (Pp + 0x4Cu > Data.size()) break;
                    const uint32_t AttribMask = ReadU32Be(Data.data() + Pp + 0x04u);
                    const size_t VsOff = ResolveRel(Data, Pp + 0x34u);
                    const size_t PsOff = ResolveRel(Data, Pp + 0x40u);
                    if (VsOff == 0u || PsOff == 0u || VsOff + 0x18u > Data.size() || PsOff + 0x18u > Data.size())
                        continue;
                    if (ReadU32Be(Data.data() + VsOff) != 0x02010000u ||
                        ReadU32Be(Data.data() + PsOff) != 0x05010000u) {
                        continue;
                    }

                    const uint32_t VsSz = ReadU32Be(Data.data() + VsOff + 0x08u);
                    const uint32_t VsDlSz = ReadU32Be(Data.data() + VsOff + 0x0Cu);
                    const size_t VsBcOff = ResolveRel(Data, VsOff + 0x10u);
                    const size_t VsDlOff = ResolveRel(Data, VsOff + 0x14u);
                    const uint32_t PsSz = ReadU32Be(Data.data() + PsOff + 0x08u);
                    const uint32_t PsDlSz = ReadU32Be(Data.data() + PsOff + 0x0Cu);
                    const size_t PsBcOff = ResolveRel(Data, PsOff + 0x10u);
                    const size_t PsDlOff = ResolveRel(Data, PsOff + 0x14u);
                    if (VsBcOff == 0u || PsBcOff == 0u || VsBcOff + VsSz > Data.size() || PsBcOff + PsSz > Data.size())
                        continue;

                    auto RegsPtr = std::make_unique<std::array<uint32_t, 0x10000>>();
                    auto& Regs = *RegsPtr;
                    std::fill(Regs.begin() + 0xA0E0u, Regs.begin() + 0xA100u, 0xFFu);
                    Regs[0xA206u] = 0x43Fu;
                    InitDefaultTextureRegisters(Regs);

                    auto ApplyDl = [&](size_t DlOff, uint32_t DlSz) {
                        if (DlOff == 0u || DlOff + DlSz > Data.size()) return;
                        const auto Dl = Renderer::Gx2::DecodeStaticDisplayList(Data.data() + DlOff, DlSz);
                        for (const auto& W : Dl.Writes) {
                            if (W.Index < Regs.size()) {
                                Regs[W.Index] = W.Value;
                                if (W.Index == 0xA238u) Renderer::Gx2::ApplySemanticClear(Regs.data(), W.Value);
                            }
                        }
                    };
                    ApplyDl(VsDlOff, VsDlSz);
                    ApplyDl(PsDlOff, PsDlSz);

                    std::vector<uint8_t> UserArrayPsUnits;
                    bool HasAlphaTex = false;
                    const size_t Sloc = ResolveRel(Data, Pp + 0x2Cu);
                    if (Sloc != 0u && Sloc + size_t(NumSamplers) * 4u <= Data.size()) {
                        for (uint8_t S = 0u; S < NumSamplers; ++S) {
                            const uint8_t VsUnit = Data[Sloc + size_t(S) * 4u];
                            const uint8_t PsUnit = Data[Sloc + size_t(S) * 4u + 2u];
                            if (VsUnit < 18u) SetSamplerRegisters(Regs, 0xE460u, VsUnit, SamplerTypes[S]);
                            if (PsUnit < 18u) {
                                SetSamplerRegisters(Regs, 0xE000u, PsUnit, SamplerTypes[S]);
                                if (SamplerNames[S].starts_with("_a")) HasAlphaTex = true;
                                if (SamplerTypes[S] == 10u && SamplerNames[S].starts_with("gsys_user")) {
                                    UserArrayPsUnits.push_back(PsUnit);
                                }
                            }
                        }
                    }

                    std::array<bool, 256> VsUses{};
                    for (uint32_t K = 0u; K < 32u; ++K) {
                        const uint32_t Sem = Regs[0xA0E0u + K];
                        if (Sem < 256u) VsUses[Sem] = true;
                    }
                    auto Layouts =
                        Detail::ExtractFvtxLayouts(Data, FvtxOffsets, SecondaryUvFormats, AttrDefs, AttribMask, VsUses);
                    if (Layouts.empty()) {
                        std::vector<Renderer::Gx2::R700FetchAttribute> Fallback;
                        for (size_t A = 0u; A < AttrDefs.size(); ++A) {
                            if (!AttrDefs[A].Valid || (A < 32u && ((AttribMask >> A) & 1u) == 0u)) continue;
                            Renderer::Gx2::R700FetchAttribute Fa;
                            if (VarTypeToFetch(AttrDefs[A].VarType, AttrDefs[A].Semantic, Fa)) Fallback.push_back(Fa);
                        }
                        Layouts.push_back({std::move(Fallback), false});
                    }

                    const auto VsBc = Data.subspan(VsBcOff, VsSz);
                    const auto PsBc = Data.subspan(PsBcOff, PsSz);
                    ++Collector.Stats.FshaPrograms;
                    const Detail::FvtxLayout* PrimaryLayout = nullptr;
                    for (const auto& Layout : Layouts) {
                        if (!PrimaryLayout && !Layout.SynthesizedUv) PrimaryLayout = &Layout;
                        PretranslatedVs CachedVs{};
                        Regs[0xA104u] = 0u;
                        if (!Collector.SubmitProgram(VsBc, PsBc, Regs, Layout.Attrs,
                                                     static_cast<uint32_t>(Layout.Attrs.size()), 0u, 0u, "FSHA", {},
                                                     &CachedVs)) {
                            continue;
                        }
                        if (!Layout.SynthesizedUv && HasAlphaTex) {
                            Regs[0xA104u] = 0xEu;
                            Collector.SubmitProgram(VsBc, PsBc, Regs, Layout.Attrs,
                                                    static_cast<uint32_t>(Layout.Attrs.size()), 0u, 0u, "FSHA", {},
                                                    &CachedVs);
                        }
                    }
                    if (!UserArrayPsUnits.empty() && !Layouts.empty()) {
                        const auto& Attrs = (PrimaryLayout ? *PrimaryLayout : Layouts.front()).Attrs;
                        PretranslatedVs CachedVs{};
                        auto UserRegsPtr = std::make_unique<std::array<uint32_t, 0x10000>>(Regs);
                        auto& UserRegs = *UserRegsPtr;
                        for (uint8_t Pu : UserArrayPsUnits) SetSamplerRegisters(UserRegs, 0xE000u, Pu, 1u);
                        UserRegs[0xA104u] = 0u;
                        Collector.SubmitProgram(VsBc, PsBc, UserRegs, Attrs, static_cast<uint32_t>(Attrs.size()), 0u,
                                                0u, "FSHA", {}, &CachedVs);
                        if (HasAlphaTex) {
                            UserRegs[0xA104u] = 0xEu;
                            Collector.SubmitProgram(VsBc, PsBc, UserRegs, Attrs, static_cast<uint32_t>(Attrs.size()),
                                                    0u, 0u, "FSHA", {}, &CachedVs);
                        }
                    }
                }
            }
        }
        Pos += 8u;
    }
}

} // namespace SplatPortEngine::Tools::CachePrepare
