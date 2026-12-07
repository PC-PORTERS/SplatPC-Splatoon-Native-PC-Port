#include "Analysis/DiscoveryDetail.hpp"
#include "Core/ElfConstants.hpp"
#include "Ppc/Decoder.hpp"
#include <algorithm>

namespace SplatPortEngine::Recompiler::Analysis {
namespace Detail {

std::optional<uint32_t> RelocTarget(const Core::Rpx::RpxModule& Module, const Core::Rpx::RpxReloc& Reloc) {
    if (Reloc.SymIndex < Module.Symbols.size())
        return Module.Symbols[Reloc.SymIndex].Address + static_cast<uint32_t>(Reloc.Addend);
    if (Reloc.SymValue) return *Reloc.SymValue + static_cast<uint32_t>(Reloc.Addend);
    return std::nullopt;
}

std::optional<Ppc::Instruction> DecodeCodeInsn(const Core::Rpx::RpxModule& Module, uint32_t Pc) {
    const auto* Sec = Module.SectionAtAddr(Pc);
    if (!Module.IsCodeAddr(Pc) || (Pc & 3u) != 0 || !Sec || uint64_t(Pc - Sec->Address) + 4 > Sec->Data.size())
        return std::nullopt;
    const auto Word = Module.ReadWord(Pc);
    return Word ? Ppc::Decode(*Word, Pc) : std::nullopt;
}

std::optional<Ppc::Instruction> FrameProofContext::DecodeAt(uint32_t Pc) const {
    if (Pc < Section.Address || uint64_t(Pc - Section.Address) + 4 > Section.Data.size()) return std::nullopt;
    const auto Word = Module.ReadWord(Pc);
    return Word ? Ppc::Decode(*Word, Pc) : std::nullopt;
}

} // namespace Detail

void FunctionDiscovery::ScanDataPointers() {
    static constexpr uint32_t MflrR0 = 0x7C0802A6u;
    static constexpr uint32_t StwuMask = 0xFFFF8000u;
    static constexpr uint32_t StwuPat = 0x94218000u;

    auto MaybeAddPrev = [&](uint32_t Val) {
        if (Val < 4) return;
        const uint32_t Prev = Val - 4;
        if (!IsValidCodeAddr(Prev)) return;
        const auto Word = Module.ReadWord(Val);
        const auto WordPrev = Module.ReadWord(Prev);
        if (!Word || !WordPrev) return;
        if ((*Word & StwuMask) == StwuPat && *WordPrev == MflrR0) {
            if (Candidates.find(Prev) == Candidates.end()) {
                AddCandidate(Prev, {});
                ++StatsValue.FromDataPtrs;
            }
        }
    };

    for (const auto& Sec : Module.Sections) {
        if (Sec.IsExecutable() || !Sec.IsAllocated() || Sec.Data.empty()) continue;
        const uint32_t ByteCount = static_cast<uint32_t>(Sec.Data.size());
        for (uint32_t Off = 0; Off + 4 <= ByteCount; Off += 4) {
            const uint32_t Val =
                (static_cast<uint32_t>(Sec.Data[Off]) << 24) | (static_cast<uint32_t>(Sec.Data[Off + 1]) << 16) |
                (static_cast<uint32_t>(Sec.Data[Off + 2]) << 8) | static_cast<uint32_t>(Sec.Data[Off + 3]);
            if ((Val & 3u) != 0 || !IsValidCodeAddr(Val)) continue;
            if (Candidates.find(Val) == Candidates.end()) {
                AddCandidate(Val, {});
                ++StatsValue.FromDataPtrs;
            }
            MaybeAddPrev(Val);
        }
    }
}

void FunctionDiscovery::ScanCalls(uint32_t Start, uint32_t End) {
    const auto Next = Candidates.upper_bound(Start);
    const uint32_t Limit = Next == Candidates.end() ? End : std::min(*Next, End);
    auto Local = [&](uint32_t Target) { return Target >= Start && Target < Limit; };

    std::vector<uint32_t> Work{Start};
    std::set<uint32_t> Seen;
    while (!Work.empty()) {
        uint32_t Pc = Work.back();
        Work.pop_back();
        for (; Local(Pc) && Pc + 4 <= End; Pc += 4) {
            if (!Seen.insert(Pc).second) break;
            const auto WordOpt = Module.ReadWord(Pc);
            if (!WordOpt) break;
            const auto Insn = Ppc::Decode(*WordOpt, Pc);
            if (!Insn) continue;

            if (Insn->IsCall() && !Insn->IsIndirectBranch()) {
                const uint32_t Target = Insn->Target;
                if (IsValidCodeAddr(Target) && Candidates.find(Target) == Candidates.end()) {
                    AddCandidate(Target, {});
                    ++StatsValue.FromCallTargets;
                }
            }

            if (Insn->IsReturn() || Insn->MnemonicKind == Ppc::Mnemonic::Bctr) break;
            if ((Insn->MnemonicKind == Ppc::Mnemonic::B || Insn->MnemonicKind == Ppc::Mnemonic::Ba) && !Insn->Lk) {
                if (Local(Insn->Target)) Work.push_back(Insn->Target);
                break;
            }
            if ((Insn->MnemonicKind == Ppc::Mnemonic::Bc || Insn->MnemonicKind == Ppc::Mnemonic::Bca) && !Insn->Lk &&
                Local(Insn->Target)) {
                Work.push_back(Insn->Target);
            }
        }
    }
}

} // namespace SplatPortEngine::Recompiler::Analysis
