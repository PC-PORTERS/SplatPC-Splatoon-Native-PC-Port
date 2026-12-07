#include "Analysis/DiscoveryDetail.hpp"
#include "Core/ElfConstants.hpp"
#include <map>
#include <unordered_map>

namespace SplatPortEngine::Recompiler::Analysis {

using Ppc::Mnemonic;

namespace Detail {

static bool PlainLeafEffect(const Ppc::Instruction& I, uint32_t& Reads, uint32_t& Writes) {
    Reads = Writes = 0;
    auto Bit = [](unsigned Reg) { return uint32_t{1} << Reg; };
    switch (I.MnemonicKind) {
    case Mnemonic::Nop: return true;
    case Mnemonic::Li:
    case Mnemonic::Lis: Writes = Bit(I.Rd); return true;
    case Mnemonic::AddI:
    case Mnemonic::AddIS:
    case Mnemonic::Lwz:
    case Mnemonic::Lbz:
    case Mnemonic::Lhz:
    case Mnemonic::Lha:
        Writes = Bit(I.Rd);
        if (I.Ra) Reads = Bit(I.Ra);
        return true;
    case Mnemonic::Stw:
    case Mnemonic::Sth:
    case Mnemonic::Stb:
        Reads = Bit(I.Rd);
        if (I.Ra) Reads |= Bit(I.Ra);
        return true;
    case Mnemonic::Mr:
    case Mnemonic::Rlwinm:
        Reads = Bit(I.Rd);
        Writes = Bit(I.Ra);
        return true;
    default: return false;
    }
}

} // namespace Detail

void FunctionDiscovery::ScanAddressTakenBackwardLeafThunks() {
    std::map<uint32_t, std::vector<uint32_t>> Incoming;
    std::set<uint32_t> Independent = Candidates;
    std::unordered_map<uint32_t, const Core::Rpx::RpxReloc*> Lows;
    std::map<uint32_t, unsigned> RelocCount;
    std::map<uint32_t, std::vector<const Core::Rpx::RpxReloc*>> Evidence;

    for (const auto& R : Module.Relocations) {
        ++RelocCount[R.Offset];
        if (R.Type == Core::Elf::RPpcAddr16Lo && (R.Offset & 3u) == 2) Lows.emplace(R.Offset, &R);
        if (R.Type != Core::Elf::RPpcAddr32 && R.Type != Core::Elf::RPpcAddr16Ha && R.Type != Core::Elf::RPpcAddr16Hi &&
            R.Type != Core::Elf::RPpcAddr16Lo)
            continue;
        const auto Target = Detail::RelocTarget(Module, R);
        if (!Target || !IsValidCodeAddr(*Target)) continue;
        Independent.insert(*Target);
        if (R.Type != Core::Elf::RPpcAddr16Lo) Evidence[*Target].push_back(&R);
    }

    for (const auto& S : Module.Sections) {
        if (!S.IsAllocated()) continue;
        for (uint32_t Off = 0; uint64_t(Off) + 4 <= S.Data.size(); Off += 4) {
            const uint32_t Pc = S.Address + Off;
            const auto Word = Module.ReadWord(Pc);
            if (!Word) continue;
            if (!S.IsExecutable()) {
                if (IsValidCodeAddr(*Word)) Independent.insert(*Word);
            } else if ((*Word >> 26) == 18 || (*Word >> 26) == 16) {
                const auto Branch = Detail::DecodeCodeInsn(Module, Pc);
                if (!Branch) continue;
                Incoming[Branch->Target].push_back(Pc);
                if (Branch->IsCall()) Independent.insert(Branch->Target);
            }
        }
    }

    constexpr uint32_t ProtectedRegs = (uint32_t{1} << 1) | (uint32_t{1} << 2) | 0xFFFFE000u;
    for (const auto& [Entry, References] : Evidence) {
        const auto Stub = Detail::DecodeCodeInsn(Module, Entry);
        if (!Stub || (Stub->MnemonicKind != Mnemonic::B && Stub->MnemonicKind != Mnemonic::Ba) || Stub->Lk ||
            Stub->Target >= Entry)
            continue;

        uint32_t PointerPc = References.front()->Offset;
        auto Report = [&](const char* Reason, uint32_t Pc, bool Accepted = false) {
            if (Config.ThunkAuditCallback) Config.ThunkAuditCallback({Entry, PointerPc, Pc, Reason, Accepted});
        };
        if (Candidates.contains(Entry)) {
            Report("existing_seed_unchanged", Entry);
            continue;
        }

        bool Formed = false;
        for (const auto* R : References) {
            if (RelocCount[R->Offset] != 1) continue;
            const auto* Sec = Module.SectionAtAddr(R->Offset);
            if (!Sec || !Sec->IsAllocated()) continue;
            if (R->Type == Core::Elf::RPpcAddr32) {
                const auto Word = Module.ReadWord(R->Offset);
                if (!Sec->IsExecutable() && !(R->Offset & 3u) && Word && *Word == Entry) {
                    Formed = true;
                    PointerPc = R->Offset;
                    break;
                }
                continue;
            }
            if ((R->Offset & 3u) != 2 || R->Offset < 2 || R->Offset > UINT32_MAX - 48) continue;
            const uint32_t UpperPc = R->Offset - 2;
            const auto Upper = Detail::DecodeCodeInsn(Module, UpperPc);
            if (!Upper || Upper->MnemonicKind != Mnemonic::Lis || Independent.contains(UpperPc) ||
                !Incoming[UpperPc].empty())
                continue;

            for (uint32_t Distance = 4; Distance <= 48; Distance += 4) {
                const uint32_t Pc = UpperPc + Distance;
                const auto Lower = Detail::DecodeCodeInsn(Module, Pc);
                if (!Lower || Module.SectionAtAddr(Pc) != Sec || Independent.contains(Pc) || !Incoming[Pc].empty())
                    break;
                if (auto Low = Lows.find(Pc + 2);
                    Low != Lows.end() && Detail::RelocTarget(Module, *Low->second) == std::optional<uint32_t>(Entry)) {
                    if (RelocCount[Pc + 2] != 1) break;
                    uint32_t Pointer = uint32_t(Upper->Imm) << 16;
                    const bool Add = (Lower->MnemonicKind == Mnemonic::AddI && Upper->Rd != 0) ||
                                     Lower->MnemonicKind == Mnemonic::AddIC;
                    if (R->Type == Core::Elf::RPpcAddr16Ha && Add && Lower->Rd == Upper->Rd && Lower->Ra == Upper->Rd)
                        Pointer += uint32_t(Lower->Imm);
                    else if (R->Type == Core::Elf::RPpcAddr16Hi && Lower->MnemonicKind == Mnemonic::OrI &&
                             Lower->Rd == Upper->Rd && Lower->Ra == Upper->Rd)
                        Pointer |= Lower->Uimm;
                    else
                        break;
                    Formed = Pointer == Entry;
                    if (Formed) PointerPc = UpperPc;
                    break;
                }
                const bool Setup = Lower->MnemonicKind == Mnemonic::Nop || Lower->MnemonicKind == Mnemonic::Li ||
                                   Lower->MnemonicKind == Mnemonic::Lis || Lower->MnemonicKind == Mnemonic::AddI ||
                                   Lower->MnemonicKind == Mnemonic::Lwz || Lower->MnemonicKind == Mnemonic::Stw ||
                                   Lower->MnemonicKind == Mnemonic::Sth || Lower->MnemonicKind == Mnemonic::Stb;
                uint32_t Reads = 0, Writes = 0;
                if (!Setup || !Detail::PlainLeafEffect(*Lower, Reads, Writes) ||
                    ((Reads | Writes) & (uint32_t{1} << Upper->Rd)))
                    break;
            }
            if (Formed) break;
        }
        if (!Formed) {
            Report("pointer_pair_not_proven", PointerPc);
            continue;
        }

        const auto* Sec = Module.SectionAtAddr(Entry);
        const uint32_t Body = Stub->Target;
        const auto Before = Entry >= 4 ? Detail::DecodeCodeInsn(Module, Entry - 4) : std::nullopt;
        const auto Separator = Body >= 4 ? Detail::DecodeCodeInsn(Module, Body - 4) : std::nullopt;
        if (Entry - Body > 64 || Module.SectionAtAddr(Body) != Sec || !Before || !Separator ||
            Before->MnemonicKind != Mnemonic::Blr || Separator->MnemonicKind != Mnemonic::Blr) {
            Report("leaf_boundary_not_proven", Body);
            continue;
        }
        if (!Incoming[Entry].empty()) {
            Report("thunk_has_direct_local_entry", Entry);
            continue;
        }

        bool Valid = true;
        for (uint32_t Pc = Body; Pc < Entry; Pc += 4) {
            if (Independent.contains(Pc)) {
                Report("leaf_has_independent_entry", Pc);
                Valid = false;
                break;
            }
            for (uint32_t Source : Incoming[Pc]) {
                if (Pc == Body && Source == Entry) continue;
                Report("leaf_has_foreign_control_flow", Pc);
                Valid = false;
                break;
            }
            if (!Valid) break;
            const auto I = Detail::DecodeCodeInsn(Module, Pc);
            uint32_t Reads = 0, Writes = 0;
            if (Pc == Entry - 4) {
                if (!I || I->MnemonicKind != Mnemonic::Blr || I->Lk) {
                    Report("leaf_has_no_exact_return", Pc);
                    Valid = false;
                }
            } else if (!I || !Detail::PlainLeafEffect(*I, Reads, Writes) || ((Reads | Writes) & ProtectedRegs)) {
                Report("leaf_has_unproved_state_effect", Pc);
                Valid = false;
                break;
            }
        }
        if (!Valid) continue;

        AddCandidate(Entry, {});
        ++StatsValue.FromBackwardLeafThunks;
        Report("isolated_backward_leaf_proven", Entry, true);
    }
}

} // namespace SplatPortEngine::Recompiler::Analysis
