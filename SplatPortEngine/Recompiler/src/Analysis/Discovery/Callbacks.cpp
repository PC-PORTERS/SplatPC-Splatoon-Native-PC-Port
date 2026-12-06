#include "Analysis/DiscoveryDetail.hpp"
#include "Core/ElfConstants.hpp"
#include <unordered_map>

namespace SplatPortEngine::Recompiler::Analysis {

using Ppc::Mnemonic;

void FunctionDiscovery::ScanFramelessCallbacks() {
    auto VolatileReg = [](unsigned R) { return R == 0 || (R >= 3 && R <= 12); };
    auto PlainSetup = [&](const Ppc::Instruction& I) {
        const bool Move = I.MnemonicKind == Mnemonic::Mr;
        const bool ImmOp = I.MnemonicKind == Mnemonic::Li || I.MnemonicKind == Mnemonic::Lis ||
                           I.MnemonicKind == Mnemonic::AddI || I.MnemonicKind == Mnemonic::AddIS;
        return (Move || ImmOp) && VolatileReg(Move ? I.Ra : I.Rd) && VolatileReg(Move ? I.Rd : I.Ra);
    };

    std::unordered_map<uint32_t, std::vector<uint32_t>> Incoming;
    for (const auto& S : Module.Sections) {
        if (!S.IsExecutable()) continue;
        for (uint32_t Off = 0; uint64_t(Off) + 4 <= S.Data.size(); Off += 4) {
            const uint32_t Pc = S.Address + Off;
            const auto I = Detail::DecodeCodeInsn(Module, Pc);
            if (!I || !I->IsBranch() || I->IsIndirectBranch()) continue;
            if (!I->IsCall()) Incoming[I->Target].push_back(Pc);
        }
    }

    std::unordered_map<uint32_t, const Core::Rpx::RpxReloc*> Lows;
    for (const auto& R : Module.Relocations) {
        if (R.Type == Core::Elf::RPpcAddr16Lo && (R.Offset & 3u) == 2) Lows.emplace(R.Offset, &R);
    }

    for (const auto& High : Module.Relocations) {
        if ((High.Type != Core::Elf::RPpcAddr16Ha && High.Type != Core::Elf::RPpcAddr16Hi) || (High.Offset & 3u) != 2 ||
            High.Offset < 2 || High.Offset > UINT32_MAX - 24)
            continue;
        const auto Target = Detail::RelocTarget(Module, High);
        const auto Upper = Detail::DecodeCodeInsn(Module, High.Offset - 2);
        if (!Target || !IsValidCodeAddr(*Target) || Candidates.contains(*Target) || !Upper ||
            Upper->MnemonicKind != Mnemonic::Lis || Upper->Rd == 1 || Upper->Rd == 2 || Upper->Rd == 13)
            continue;

        bool FormedPointer = false;
        for (uint32_t Distance = 4; Distance <= 24; Distance += 4) {
            const uint32_t Pc = High.Offset - 2 + Distance;
            const auto Low = Detail::DecodeCodeInsn(Module, Pc);
            if (!Low || !Incoming[Pc].empty()) break;
            if (auto Pair = Lows.find(Pc + 2);
                Pair != Lows.end() && Detail::RelocTarget(Module, *Pair->second) == Target) {
                uint32_t Formed = uint32_t(Upper->Imm) << 16;
                const bool SignedAdd =
                    (Low->MnemonicKind == Mnemonic::AddI && Upper->Rd != 0) || Low->MnemonicKind == Mnemonic::AddIC;
                if (SignedAdd && Low->Rd == Upper->Rd && Low->Ra == Upper->Rd && High.Type == Core::Elf::RPpcAddr16Ha)
                    Formed += uint32_t(Low->Imm);
                else if (Low->MnemonicKind == Mnemonic::OrI && Low->Rd == Upper->Rd && Low->Ra == Upper->Rd &&
                         High.Type == Core::Elf::RPpcAddr16Hi)
                    Formed |= Low->Uimm;
                else
                    break;
                FormedPointer = Formed == *Target;
                break;
            }
            if (Low->MnemonicKind == Mnemonic::Mr) {
                if (Low->Ra == Upper->Rd || Low->Rd == Upper->Rd || !VolatileReg(Low->Ra)) break;
                continue;
            }
            const bool Setup = Low->MnemonicKind == Mnemonic::Li || Low->MnemonicKind == Mnemonic::Lis ||
                               Low->MnemonicKind == Mnemonic::AddI || Low->MnemonicKind == Mnemonic::Lwz;
            if (!Setup || Low->Rd == Upper->Rd ||
                ((Low->MnemonicKind == Mnemonic::AddI || Low->MnemonicKind == Mnemonic::Lwz) && Low->Ra == Upper->Rd))
                break;
        }

        const auto First = Detail::DecodeCodeInsn(Module, *Target);
        if (!FormedPointer || *Target < 8 || !First || First->IsBranch()) continue;
        const auto Previous = Detail::DecodeCodeInsn(Module, *Target - 4);
        bool Separated = Previous && Previous->MnemonicKind == Mnemonic::Blr && !Previous->Lk;
        if (!Separated && Previous && !Previous->Lk &&
            (Previous->MnemonicKind == Mnemonic::B || Previous->MnemonicKind == Mnemonic::Ba) &&
            Candidates.contains(Previous->Target))
            Separated = true;
        if (!Separated) continue;

        std::set<uint32_t> Body;
        std::set<std::pair<uint32_t, bool>> Active, Done;
        bool TailCtr = false, CtrSet = false;
        std::function<bool(uint32_t, bool)> Visit = [&](uint32_t Pc, bool Compared) {
            if (Pc < *Target || uint64_t(Pc) - *Target >= 64 || (Pc != *Target && Candidates.contains(Pc)))
                return false;
            const auto Key = std::pair(Pc, Compared);
            if (Active.contains(Key)) return false;
            if (Done.contains(Key)) return true;
            const auto I = Detail::DecodeCodeInsn(Module, Pc);
            if (!I || I->IsCall()) return false;
            Active.insert(Key);
            Body.insert(Pc);
            bool Ok = false;
            if (I->MnemonicKind == Mnemonic::Blr) {
                Ok = true;
            } else if (I->MnemonicKind == Mnemonic::Bctr && !I->Lk && (I->Bo & ~1u) == 20) {
                Ok = true;
                TailCtr = true;
            } else if (I->MnemonicKind == Mnemonic::MtCtr) {
                Ok = VolatileReg(I->Rd) && Visit(Pc + 4, Compared);
                if (Ok) CtrSet = true;
            } else if (I->MnemonicKind == Mnemonic::Mr && I->Rc) {
                Ok = VolatileReg(I->Ra) && VolatileReg(I->Rd) && Visit(Pc + 4, true);
            } else if (I->MnemonicKind == Mnemonic::Bclr) {
                Ok = Compared && ((I->Bo & ~1u) == 4 || (I->Bo & ~1u) == 12) && I->Bi < 4 && Visit(Pc + 4, Compared);
            } else if (I->MnemonicKind == Mnemonic::CmpI || I->MnemonicKind == Mnemonic::CmpLI) {
                Ok = I->Rd == 0 && VolatileReg(I->Ra) && Visit(Pc + 4, true);
            } else if (I->MnemonicKind == Mnemonic::Cmp || I->MnemonicKind == Mnemonic::CmpL) {
                Ok = I->Rd == 0 && VolatileReg(I->Ra) && VolatileReg(I->Rb) && Visit(Pc + 4, true);
            } else if (I->MnemonicKind == Mnemonic::Bc || I->MnemonicKind == Mnemonic::Bca) {
                Ok = Compared && ((I->Bo & ~1u) == 4 || (I->Bo & ~1u) == 12) && I->Bi < 4 && I->Target > Pc &&
                     Visit(I->Target, Compared) && Visit(Pc + 4, Compared);
            } else if (I->MnemonicKind == Mnemonic::B || I->MnemonicKind == Mnemonic::Ba) {
                Ok = I->Target > Pc && Visit(I->Target, Compared);
            } else {
                const bool Memory = I->MnemonicKind == Mnemonic::Lwz || I->MnemonicKind == Mnemonic::LwzU ||
                                    I->MnemonicKind == Mnemonic::Lhz || I->MnemonicKind == Mnemonic::Lha ||
                                    I->MnemonicKind == Mnemonic::Lbz || I->MnemonicKind == Mnemonic::Stw ||
                                    I->MnemonicKind == Mnemonic::Sth || I->MnemonicKind == Mnemonic::Stb;
                const bool Arith = (I->MnemonicKind == Mnemonic::Add || I->MnemonicKind == Mnemonic::SubF ||
                                    I->MnemonicKind == Mnemonic::AddC || I->MnemonicKind == Mnemonic::AddE ||
                                    I->MnemonicKind == Mnemonic::SubFC || I->MnemonicKind == Mnemonic::SubFE ||
                                    I->MnemonicKind == Mnemonic::Neg) &&
                                   !I->Oe && VolatileReg(I->Rd) && VolatileReg(I->Ra) && VolatileReg(I->Rb);
                Ok = ((Memory && VolatileReg(I->Rd) && VolatileReg(I->Ra) &&
                       (I->MnemonicKind != Mnemonic::LwzU || (I->Ra != 0 && I->Ra != I->Rd))) ||
                      PlainSetup(*I) || Arith || I->MnemonicKind == Mnemonic::Nop) &&
                     Visit(Pc + 4, Compared);
            }
            Active.erase(Key);
            if (Ok) Done.insert(Key);
            return Ok;
        };

        if (!Visit(*Target, false) || (TailCtr && !CtrSet)) continue;
        bool Shared = false;
        for (uint32_t Pc : Body) {
            for (uint32_t Source : Incoming[Pc]) {
                if (!Body.contains(Source)) Shared = true;
            }
        }
        if (Shared) continue;
        AddCandidate(*Target, {});
        ++StatsValue.FromCodePtrRelocs;
    }
}

} // namespace SplatPortEngine::Recompiler::Analysis
