#include "Collector.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <memory>

namespace SplatPortEngine::Tools::CachePrepare {

void ExtractBahsShaders(std::span<const uint8_t> Data, std::string_view NameHint, AotCollector& Collector) {
    if (Data.size() < 28u) return;
    const bool IsLght = NameHint.find("agl_technique_lght") != std::string_view::npos;
    const bool IsGambitProc = NameHint.find("Gambit_Proc") != std::string_view::npos;
    const uint32_t NameLen = ReadU32Le(Data.data() + 20u);
    const size_t Pos = 24u + size_t(NameLen);
    if (Pos + 8u > Data.size()) return;
    const uint32_t Count = ReadU32Le(Data.data() + Pos + 4u);
    size_t Cur = Pos + 8u;

    struct BahsStage {
        bool Valid{false};
        std::array<uint8_t, 0x134> DescBe{};
        std::span<const uint8_t> Bytecode;
        std::vector<std::pair<uint32_t, uint32_t>> Samplers;
        std::vector<Renderer::Gx2::R700FetchAttribute> Attributes;
        uint32_t NumAttribs{0};
    };

    BahsStage LastVs{};
    for (uint32_t I = 0u; I < Count && Cur + 16u <= Data.size(); ++I) {
        const uint32_t Esz = ReadU32Le(Data.data() + Cur);
        const uint32_t Stype = ReadU32Le(Data.data() + Cur + 4u);
        const uint32_t BodySz = ReadU32Le(Data.data() + Cur + 12u);
        if (Esz < 16u || Cur + Esz > Data.size() || BodySz > Esz - 16u) break;
        const auto Base = Data.subspan(Cur + 16u, BodySz);

        if (Stype == 0u && Base.size() >= 0x134u) {
            if (ReadU32Le(Base.data() + 0xD8u) == 2u) {
                LastVs = {};
                Cur += Esz;
                continue;
            }
            BahsStage Vs{};
            const uint32_t BcSz = ReadU32Le(Base.data() + 0xD0u);
            const uint32_t BcOff = ReadU32Le(Base.data() + 0xD4u);
            if (BcSz > 0u && BcOff + BcSz <= Base.size()) {
                for (size_t Off = 0u; Off < 0x134u; Off += 4u)
                    WriteU32Be(Vs.DescBe.data() + Off, ReadU32Le(Base.data() + Off));
                Vs.Bytecode = Base.subspan(BcOff, BcSz);
                const uint32_t SvC = ReadU32Le(Base.data() + 0xFCu);
                const uint32_t SvP = ReadU32Le(Base.data() + 0x100u);
                if (SvP + size_t(SvC) * 12u <= Base.size()) {
                    for (uint32_t S = 0u; S < SvC; ++S) {
                        Vs.Samplers.emplace_back(ReadU32Le(Base.data() + SvP + size_t(S) * 12u + 8u),
                                                 ReadU32Le(Base.data() + SvP + size_t(S) * 12u + 4u));
                    }
                }
                const uint32_t AvC = ReadU32Le(Base.data() + 0x104u);
                const uint32_t AvP = ReadU32Le(Base.data() + 0x108u);
                Vs.NumAttribs = AvC;
                if (AvP + size_t(AvC) * 16u <= Base.size()) {
                    for (uint32_t A = 0u; A < AvC; ++A) {
                        Renderer::Gx2::R700FetchAttribute Fa;
                        if (VarTypeToFetch(ReadU32Le(Base.data() + AvP + size_t(A) * 16u + 4u),
                                           ReadU32Le(Base.data() + AvP + size_t(A) * 16u + 12u), Fa)) {
                            Vs.Attributes.push_back(Fa);
                        }
                    }
                }
                Vs.Valid = true;
            }
            LastVs = std::move(Vs);
        } else if (Stype == 1u && Base.size() >= 0xE8u && LastVs.Valid) {
            const uint32_t BcSz = ReadU32Le(Base.data() + 0xA4u);
            const uint32_t BcOff = ReadU32Le(Base.data() + 0xA8u);
            if (BcSz > 0u && BcOff + BcSz <= Base.size()) {
                std::array<uint8_t, 0xE8> PsDescBe{};
                for (size_t Off = 0u; Off < 0xE8u; Off += 4u)
                    WriteU32Be(PsDescBe.data() + Off, ReadU32Le(Base.data() + Off));

                auto RegsPtr = std::make_unique<std::array<uint32_t, 0x10000>>();
                auto& Regs = *RegsPtr;
                Regs[0xA206u] = 0x43Fu;
                InitDefaultTextureRegisters(Regs);
                Renderer::Gx2::ExtractShaderRegisters(Regs.data(), LastVs.DescBe.data(), false);
                Renderer::Gx2::ExtractShaderRegisters(Regs.data(), PsDescBe.data(), true);
                for (const auto& [Loc, Vtype] : LastVs.Samplers) SetSamplerRegisters(Regs, 0xE460u, Loc, Vtype);

                const uint32_t SvC = ReadU32Le(Base.data() + 0xD0u);
                const uint32_t SvP = ReadU32Le(Base.data() + 0xD4u);
                bool Ps02D = false;
                bool Ps0Arr = false;
                if (SvP + size_t(SvC) * 12u <= Base.size()) {
                    for (uint32_t S = 0u; S < SvC; ++S) {
                        const uint32_t Vtype = ReadU32Le(Base.data() + SvP + size_t(S) * 12u + 4u);
                        const uint32_t Loc = ReadU32Le(Base.data() + SvP + size_t(S) * 12u + 8u);
                        SetSamplerRegisters(Regs, 0xE000u, Loc, Vtype);
                        if (Loc == 0u && Vtype == 1u) Ps02D = true;
                        if (Loc == 0u && Vtype == 10u) Ps0Arr = true;
                    }
                }

                const auto PsBc = Base.subspan(BcOff, BcSz);
                ++Collector.Stats.BahsPairs;
                PretranslatedVs CachedVs{};
                for (uint32_t Alpha : {0u, 0xAu, 0xCu, 0xEu}) {
                    Regs[0xA104u] = Alpha;
                    Collector.SubmitProgram(LastVs.Bytecode, PsBc, Regs, LastVs.Attributes, LastVs.NumAttribs, 0u, 0u,
                                            "BAHS", {}, &CachedVs);
                }
                if (IsLght && Ps02D) {
                    auto ArrRegsPtr = std::make_unique<std::array<uint32_t, 0x10000>>(Regs);
                    auto& ArrRegs = *ArrRegsPtr;
                    SetSamplerRegisters(ArrRegs, 0xE000u, 0u, 10u);
                    for (uint32_t Alpha : {0u, 0xAu, 0xCu, 0xEu}) {
                        ArrRegs[0xA104u] = Alpha;
                        Collector.SubmitProgram(LastVs.Bytecode, PsBc, ArrRegs, LastVs.Attributes, LastVs.NumAttribs,
                                                0u, 0u, "BAHS", {}, &CachedVs);
                    }
                }
                if (IsGambitProc && Ps0Arr) {
                    auto D2RegsPtr = std::make_unique<std::array<uint32_t, 0x10000>>(Regs);
                    auto& D2Regs = *D2RegsPtr;
                    SetSamplerRegisters(D2Regs, 0xE000u, 0u, 1u);
                    for (uint32_t Alpha : {0u, 0xAu, 0xCu, 0xEu}) {
                        D2Regs[0xA104u] = Alpha;
                        Collector.SubmitProgram(LastVs.Bytecode, PsBc, D2Regs, LastVs.Attributes, LastVs.NumAttribs, 0u,
                                                0u, "BAHS", {}, &CachedVs);
                    }
                }
                Regs[0xA104u] = 0u;
                Collector.SubmitProgram(LastVs.Bytecode, PsBc, Regs, LastVs.Attributes, LastVs.NumAttribs, 0u, 1u,
                                        "BAHS");
                if (LastVs.Attributes.size() >= 2u) {
                    const bool Sorted =
                        std::is_sorted(LastVs.Attributes.begin(), LastVs.Attributes.end(),
                                       [](const auto& A, const auto& B) { return A.Semantic < B.Semantic; });
                    if (!Sorted) {
                        auto SortedAttrs = LastVs.Attributes;
                        std::stable_sort(SortedAttrs.begin(), SortedAttrs.end(),
                                         [](const auto& A, const auto& B) { return A.Semantic < B.Semantic; });
                        Collector.SubmitProgram(LastVs.Bytecode, PsBc, Regs, SortedAttrs,
                                                static_cast<uint32_t>(SortedAttrs.size()), 0u, 0u, "BAHS");
                        Collector.SubmitProgram(LastVs.Bytecode, PsBc, Regs, SortedAttrs,
                                                static_cast<uint32_t>(SortedAttrs.size()), 0u, 1u, "BAHS");
                    }
                    if (LastVs.Attributes.size() == 2u && LastVs.Attributes[0].Format == 0x811u &&
                        LastVs.Attributes[1].Format == 0x80Du) {
                        auto F2 = LastVs.Attributes;
                        if (VarTypeToFetch(9u, F2[0].Semantic, F2[0])) {
                            Collector.SubmitProgram(LastVs.Bytecode, PsBc, Regs, F2, 2u, 0u, 0u, "BAHS");
                        }
                    }
                } else if (LastVs.Attributes.size() == 1u) {
                    if (LastVs.Attributes[0].Format == 0x80Du || LastVs.Attributes[0].Format == 0x811u) {
                        auto Alt = LastVs.Attributes;
                        const uint32_t Target = Alt[0].Format == 0x80Du ? 10u : 9u;
                        if (VarTypeToFetch(Target, Alt[0].Semantic, Alt[0])) {
                            Collector.SubmitProgram(LastVs.Bytecode, PsBc, Regs, Alt, 1u, 0u, 0u, "BAHS");
                        }
                    }
                    if (LastVs.Attributes[0].Semantic == 0u) {
                        auto Padded = LastVs.Attributes;
                        Renderer::Gx2::R700FetchAttribute Extra{};
                        if (VarTypeToFetch(9u, 1u, Extra)) {
                            Padded.push_back(Extra);
                            Collector.SubmitProgram(LastVs.Bytecode, PsBc, Regs, Padded, 2u, 0u, 0u, "BAHS");
                        }
                    }
                }
            }
        } else if (Stype == 2u) {
            LastVs = {};
        }
        Cur += Esz;
    }
}

namespace Detail {

constexpr size_t MaxArchiveDepth = 16u;

void ProcessRomBlobDepth(std::string_view Name, std::span<const uint8_t> Data, AotCollector& Collector, size_t Depth) {
    if (Depth > MaxArchiveDepth) return;
    std::vector<uint8_t> Unpacked;
    if (Data.size() >= 16u && std::memcmp(Data.data(), "Yaz0", 4u) == 0) {
        if (!DecompressYaz0(Data, Unpacked)) return;
        Data = Unpacked;
    }
    if (Data.size() < 4u) return;
    if (std::memcmp(Data.data(), "SARC", 4u) == 0) {
        std::vector<SarcEntry> Entries;
        if (ParseSarc(Data, Entries)) {
            for (const auto& E : Entries) ProcessRomBlobDepth(E.Name, E.Data, Collector, Depth + 1u);
        }
    } else if (std::memcmp(Data.data(), "FRES", 4u) == 0) {
        ExtractFresShaders(Data, Collector);
    } else if (std::memcmp(Data.data(), "BAHS", 4u) == 0) {
        ExtractBahsShaders(Data, Name, Collector);
    } else if (std::memcmp(Data.data(), "Gfx2", 4u) == 0 || std::memcmp(Data.data(), "EFTB", 4u) == 0) {
        ExtractGfx2Shaders(Data, Name, Collector);
    }
}

} // namespace Detail

void ProcessRomBlob(std::string_view Name, std::span<const uint8_t> Data, AotCollector& Collector) {
    Detail::ProcessRomBlobDepth(Name, Data, Collector, 0u);
}

} // namespace SplatPortEngine::Tools::CachePrepare
