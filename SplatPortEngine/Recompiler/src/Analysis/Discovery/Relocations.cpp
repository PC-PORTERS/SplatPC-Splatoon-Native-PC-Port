#include "Analysis/DiscoveryDetail.hpp"
#include "Core/ElfConstants.hpp"
#include "Ppc/Decoder.hpp"
#include <unordered_map>

namespace SplatPortEngine::Recompiler::Analysis {

using Ppc::Mnemonic;

bool FunctionDiscovery::IsIsolatedLeaf(uint32_t Addr, const std::set<uint32_t>& BranchTargets) const {
    if (Addr < 4 || BranchTargets.contains(Addr)) return false;
    const auto Previous = Detail::DecodeCodeInsn(Module, Addr - 4);
    const auto First = Detail::DecodeCodeInsn(Module, Addr);
    if (!Previous || Previous->MnemonicKind != Mnemonic::Blr || Previous->Lk || !First || First->IsBranch())
        return false;

    constexpr uint32_t MaxLeafBytes = 64 * 4;
    std::unordered_map<uint32_t, uint8_t> State;
    std::function<bool(uint32_t)> Visit = [&](uint32_t Pc) {
        if (Pc < Addr || uint64_t(Pc) - Addr >= MaxLeafBytes) return false;
        if (auto Found = State.find(Pc); Found != State.end()) return Found->second == 2;
        const auto Insn = Detail::DecodeCodeInsn(Module, Pc);
        if (!Insn || Insn->MnemonicKind == Mnemonic::Unknown || Insn->IsCall()) return false;
        State[Pc] = 1;
        bool Valid = false;
        if (Insn->MnemonicKind == Mnemonic::Blr)
            Valid = true;
        else if (Insn->MnemonicKind == Mnemonic::Bclr)
            Valid = Visit(Pc + 4);
        else if (Insn->IsIndirectBranch())
            Valid = false;
        else if (Insn->MnemonicKind == Mnemonic::B || Insn->MnemonicKind == Mnemonic::Ba)
            Valid = Visit(Insn->Target);
        else if (Insn->IsBranch())
            Valid = Visit(Insn->Target) && Visit(Pc + 4);
        else if (Insn->Class != Ppc::InstrClass::System)
            Valid = Visit(Pc + 4);
        if (Valid) State[Pc] = 2;
        return Valid;
    };
    return Visit(Addr);
}

void FunctionDiscovery::ScanCodePointerRelocations() {
    std::unordered_map<uint32_t, const Core::Rpx::RpxReloc*> LowMap;
    for (const auto& Reloc : Module.Relocations) {
        if (Reloc.Type == Core::Elf::RPpcAddr16Lo && (Reloc.Offset & 3u) == 2) LowMap.emplace(Reloc.Offset, &Reloc);
    }

    std::set<uint32_t> BranchTargets;
    for (const auto& Sec : Module.Sections) {
        if (!Sec.IsExecutable()) continue;
        for (uint32_t Off = 0; uint64_t(Off) + 4 <= Sec.Data.size(); Off += 4) {
            const uint32_t Word = (uint32_t(Sec.Data[Off]) << 24) | (uint32_t(Sec.Data[Off + 1]) << 16) |
                                  (uint32_t(Sec.Data[Off + 2]) << 8) | Sec.Data[Off + 3];
            if (((Word >> 26) == 18 || (Word >> 26) == 16) && !(Word & 1u)) {
                if (auto Branch = Ppc::Decode(Word, Sec.Address + Off)) BranchTargets.insert(Branch->Target);
            }
        }
    }

    for (const auto& High : Module.Relocations) {
        if ((High.Type != Core::Elf::RPpcAddr16Ha && High.Type != Core::Elf::RPpcAddr16Hi) || (High.Offset & 3u) != 2 ||
            High.Offset > UINT32_MAX - 4)
            continue;

        uint32_t Distance = 4;
        auto Pair = LowMap.find(High.Offset + Distance);
        if (Pair == LowMap.end()) {
            const uint32_t BetweenPc = High.Offset + 2;
            const auto UpperWord = Module.ReadWord(High.Offset - 2);
            const auto BetweenWord = Module.ReadWord(BetweenPc);
            const auto Upper = UpperWord ? Ppc::Decode(*UpperWord, High.Offset - 2) : std::nullopt;
            const auto Between = BetweenWord ? Ppc::Decode(*BetweenWord, BetweenPc) : std::nullopt;
            if (!Upper || Upper->MnemonicKind != Mnemonic::Lis || !Between || Between->MnemonicKind != Mnemonic::LwzX ||
                Between->Rd == Upper->Rd || (Between->Ra != 0 && Between->Ra == Upper->Rd) ||
                Between->Rb == Upper->Rd || BranchTargets.contains(BetweenPc) || BranchTargets.contains(BetweenPc + 4))
                continue;
            Distance = 8;
            Pair = LowMap.find(High.Offset + Distance);
        }

        const auto Value = Detail::RelocTarget(Module, High);
        if (Pair == LowMap.end() || !Value || Detail::RelocTarget(Module, *Pair->second) != Value ||
            !IsValidCodeAddr(*Value) || Candidates.contains(*Value))
            continue;

        const uint32_t Pc = High.Offset - 2;
        const auto* Sec = Module.SectionAtAddr(Pc);
        if (!Sec || !Sec->IsExecutable() || uint64_t(Pc - Sec->Address) + Distance + 4 > Sec->Data.size()) continue;

        const auto UpperWord = Module.ReadWord(Pc);
        const auto LowerWord = Module.ReadWord(Pc + Distance);
        if (!UpperWord || !LowerWord) continue;
        const auto Upper = Ppc::Decode(*UpperWord, Pc);
        const auto Lower = Ppc::Decode(*LowerWord, Pc + Distance);
        if (!Upper || !Lower || Upper->MnemonicKind != Mnemonic::Lis) continue;

        uint32_t Formed = uint32_t(Upper->Imm) << 16;
        if (Lower->MnemonicKind == Mnemonic::AddI && Upper->Rd != 0 && Lower->Rd == Upper->Rd && Lower->Ra == Upper->Rd)
            Formed += uint32_t(Lower->Imm);
        else if (Lower->MnemonicKind == Mnemonic::OrI && Lower->Rd == Upper->Rd && Lower->Ra == Upper->Rd)
            Formed |= Lower->Uimm;
        else
            continue;

        if (Formed != *Value || !IsIsolatedLeaf(*Value, BranchTargets)) continue;
        AddCandidate(*Value, {});
        ++StatsValue.FromCodePtrRelocs;
    }
}

} // namespace SplatPortEngine::Recompiler::Analysis
