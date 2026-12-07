#include "Analysis/DiscoveryDetail.hpp"
#include "Core/ElfConstants.hpp"
#include <unordered_map>

namespace SplatPortEngine::Recompiler::Analysis {

using Ppc::Mnemonic;

void FunctionDiscovery::ScanAddressTakenTailCallbacks() {
    std::set<uint32_t> Callable;
    for (const auto& S : Module.Symbols) {
        if (Config.AnalyzeSymbolTable && S.IsFunction()) Callable.insert(S.Address);
    }
    for (const auto& E : Module.Exports) {
        if (Config.AnalyzeExports && !E.IsData) Callable.insert(E.Address);
    }
    Callable.insert(CrossFunctionTails.begin(), CrossFunctionTails.end());

    std::unordered_map<uint32_t, std::vector<uint32_t>> Incoming;
    for (const auto& S : Module.Sections) {
        if (!S.IsExecutable()) continue;
        for (uint32_t Off = 0; uint64_t(Off) + 4 <= S.Data.size(); Off += 4) {
            const auto I = Detail::DecodeCodeInsn(Module, S.Address + Off);
            if (!I || !I->IsBranch() || I->IsIndirectBranch()) continue;
            if (I->IsCall())
                Callable.insert(I->Target);
            else
                Incoming[I->Target].push_back(S.Address + Off);
        }
    }
    std::erase_if(Callable, [&](uint32_t Pc) { return !Candidates.contains(Pc) || !IsValidCodeAddr(Pc); });

    std::set<uint32_t> ImportStubs;
    for (const auto& Imp : Module.Imports) {
        if (!Imp.IsData) ImportStubs.insert(Imp.StubAddress);
    }

    for (uint32_t Pc : Candidates) {
        if (Pc < 4 || Callable.contains(Pc)) continue;
        const auto Prev = Detail::DecodeCodeInsn(Module, Pc - 4);
        const auto Head = Detail::DecodeCodeInsn(Module, Pc);
        if (!Prev || !Head || Prev->Lk) continue;
        const bool Separated = Prev->MnemonicKind == Mnemonic::Blr || Prev->MnemonicKind == Mnemonic::B ||
                               Prev->MnemonicKind == Mnemonic::Ba ||
                               (Prev->MnemonicKind == Mnemonic::Bctr && (Prev->Bo & ~1u) == 20);
        const bool Prologue = (Head->MnemonicKind == Mnemonic::MfLr && Head->Rd == 0) ||
                              (Head->MnemonicKind == Mnemonic::StwU && Head->Rd == 1 && Head->Ra == 1 && Head->Imm < 0);
        if (Separated && Prologue) Callable.insert(Pc);
    }

    std::unordered_map<uint32_t, const Core::Rpx::RpxReloc*> Lows;
    for (const auto& R : Module.Relocations) {
        if (R.Type == Core::Elf::RPpcAddr16Lo && (R.Offset & 3u) == 2) Lows.emplace(R.Offset, &R);
    }

    std::set<uint32_t> Pointers, VolatileSetupPointers;
    for (const auto& High : Module.Relocations) {
        if ((High.Type != Core::Elf::RPpcAddr16Ha && High.Type != Core::Elf::RPpcAddr16Hi) || (High.Offset & 3u) != 2 ||
            High.Offset < 2 || High.Offset > UINT32_MAX - 64)
            continue;
        const auto Value = Detail::RelocTarget(Module, High);
        const auto Upper = Detail::DecodeCodeInsn(Module, High.Offset - 2);
        if (!Value || !IsValidCodeAddr(*Value) || !Upper || Upper->MnemonicKind != Mnemonic::Lis) continue;

        bool VolatileSetup = Upper->Rd != 1 && Upper->Rd != 2 && Upper->Rd != 13;
        for (uint32_t Distance = 4; Distance <= 64; Distance += 4) {
            const uint32_t Pc = High.Offset - 2 + Distance;
            const auto Low = Detail::DecodeCodeInsn(Module, Pc);
            if (!Low || !Incoming[Pc].empty()) break;
            if (auto Pair = Lows.find(Pc + 2);
                Pair != Lows.end() && Detail::RelocTarget(Module, *Pair->second) == Value) {
                uint32_t Formed = uint32_t(Upper->Imm) << 16;
                const bool Add =
                    (Low->MnemonicKind == Mnemonic::AddI && Upper->Rd != 0) || Low->MnemonicKind == Mnemonic::AddIC;
                if (Add && Low->Rd == Upper->Rd && Low->Ra == Upper->Rd && High.Type == Core::Elf::RPpcAddr16Ha)
                    Formed += uint32_t(Low->Imm);
                else if (Low->MnemonicKind == Mnemonic::OrI && Low->Rd == Upper->Rd && Low->Ra == Upper->Rd &&
                         High.Type == Core::Elf::RPpcAddr16Hi)
                    Formed |= Low->Uimm;
                else
                    break;
                if (Formed == *Value) {
                    Pointers.insert(*Value);
                    if (VolatileSetup) VolatileSetupPointers.insert(*Value);
                }
                break;
            }
            if (Low->MnemonicKind == Mnemonic::Mr && !Low->Rc && Low->Rd == Low->Rb && Low->Rd != Upper->Rd &&
                Low->Ra != Upper->Rd) {
                VolatileSetup &= Low->Ra == 0 || (Low->Ra >= 3 && Low->Ra <= 12);
                continue;
            }
            const bool IntStore = Low->MnemonicKind == Mnemonic::Stw || Low->MnemonicKind == Mnemonic::Sth ||
                                  Low->MnemonicKind == Mnemonic::Stb;
            const bool FpStore = Low->MnemonicKind == Mnemonic::Stfs || Low->MnemonicKind == Mnemonic::Stfd;
            if ((IntStore || FpStore) && Low->Ra != Upper->Rd && (FpStore || Low->Rd != Upper->Rd)) continue;
            const bool IdxStore = Low->MnemonicKind == Mnemonic::StwX || Low->MnemonicKind == Mnemonic::SthX ||
                                  Low->MnemonicKind == Mnemonic::StbX;
            if (IdxStore && Low->Ra != Upper->Rd && Low->Rb != Upper->Rd && Low->Rd != Upper->Rd) continue;
            if (Low->MnemonicKind == Mnemonic::Stmw && Low->Ra != Upper->Rd && Upper->Rd < Low->Rd) continue;
            if (Low->MnemonicKind == Mnemonic::AddIC && Low->Rd != Upper->Rd && Low->Ra != Upper->Rd) continue;
            const bool XForm = Low->MnemonicKind == Mnemonic::SubF || Low->MnemonicKind == Mnemonic::SubFC ||
                               Low->MnemonicKind == Mnemonic::SubFE || Low->MnemonicKind == Mnemonic::Add ||
                               Low->MnemonicKind == Mnemonic::AddE;
            if (XForm && Low->Rd != Upper->Rd && Low->Ra != Upper->Rd && Low->Rb != Upper->Rd) continue;
            const bool Setup = Low->MnemonicKind == Mnemonic::Lis || Low->MnemonicKind == Mnemonic::Li ||
                               Low->MnemonicKind == Mnemonic::AddI || Low->MnemonicKind == Mnemonic::Lwz;
            if (!Setup || Low->Rd == Upper->Rd ||
                ((Low->MnemonicKind == Mnemonic::AddI || Low->MnemonicKind == Mnemonic::Lwz) && Low->Ra == Upper->Rd))
                break;
        }
    }

    auto Terminal = [&](uint32_t Pc) {
        const auto I = Detail::DecodeCodeInsn(Module, Pc);
        return I && (I->MnemonicKind == Mnemonic::Blr ||
                     (I->MnemonicKind == Mnemonic::Bctr && !I->Lk && (I->Bo & ~1u) == 20) ||
                     ((I->MnemonicKind == Mnemonic::B || I->MnemonicKind == Mnemonic::Ba) &&
                      (Callable.contains(I->Target) || Pointers.contains(I->Target))));
    };

    for (uint32_t Addr : Pointers) {
        if (Candidates.contains(Addr) || Addr < 4 || !Terminal(Addr - 4)) continue;
        const auto First = Detail::DecodeCodeInsn(Module, Addr);
        if (!First) continue;
        if (First->MnemonicKind == Mnemonic::Blr) {
            if (Incoming[Addr].empty()) {
                AddCandidate(Addr, {});
                ++StatsValue.FromTailCallbacks;
            }
            continue;
        }
        if (First->IsBranch()) {
            if ((First->MnemonicKind == Mnemonic::B || First->MnemonicKind == Mnemonic::Ba) && Incoming[Addr].empty() &&
                Candidates.contains(First->Target) && First->Target != Addr) {
                AddCandidate(Addr, {});
                ++StatsValue.FromTailCallbacks;
            }
            continue;
        }

        std::set<uint32_t> Body, Tails;
        bool Conditional = false, GuardedReturn = false, PlainReturn = false, IndirectTail = false;
        bool UpdateLoad = false, UnprovedUpdateArith = false;
        const auto FrameHead = Detail::DecodeCodeInsn(Module, Addr + 4);
        const bool FpFrame = First->MnemonicKind == Mnemonic::FCmpU && First->Rd == 0 && FrameHead &&
                             FrameHead->MnemonicKind == Mnemonic::StwU && FrameHead->Rd == 1 && FrameHead->Ra == 1 &&
                             FrameHead->Imm <= -8 && FrameHead->Imm >= -256 && (FrameHead->Imm & 7) == 0;
        if (FpFrame) {
            if (!Detail::VerifyFpFrameTailCallback(Module, Candidates, Addr, *First, Body, Conditional, PlainReturn))
                continue;
        } else if (!Detail::VerifyFramelessTailCallback(Module, Candidates, Callable, ImportStubs, Incoming, Addr, Body,
                                                        Tails, Conditional, GuardedReturn, PlainReturn, IndirectTail,
                                                        UpdateLoad, UnprovedUpdateArith)) {
            continue;
        }

        if (UpdateLoad && (!VolatileSetupPointers.contains(Addr) || UnprovedUpdateArith)) continue;
        const auto TailCount = Tails.size() + (IndirectTail ? 1u : 0u);
        const bool ArgThunk = !Conditional && TailCount == 1;
        const bool PlainLeaf = TailCount == 0 && PlainReturn;
        if (!ArgThunk && !PlainLeaf &&
            (!Conditional || (TailCount < 2 && !(GuardedReturn && TailCount == 1) && !PlainReturn)))
            continue;

        bool Owned = false;
        for (uint32_t Pc : Body) {
            for (uint32_t Source : Incoming[Pc]) {
                if (Body.contains(Source)) continue;
                const auto Stub = Detail::DecodeCodeInsn(Module, Source);
                const bool Indep = Pc == Addr && Pointers.contains(Source) && Source >= 4 && !Body.contains(Source) &&
                                   Incoming[Source].empty() && Terminal(Source - 4) && Stub &&
                                   (Stub->MnemonicKind == Mnemonic::B || Stub->MnemonicKind == Mnemonic::Ba) &&
                                   Stub->Target == Addr;
                if (!Indep) Owned = true;
            }
        }
        if (Owned) continue;
        AddCandidate(Addr, {});
        ++StatsValue.FromTailCallbacks;
    }
}

} // namespace SplatPortEngine::Recompiler::Analysis
