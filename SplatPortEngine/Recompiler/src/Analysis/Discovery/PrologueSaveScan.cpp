#include "Analysis/DiscoveryDetail.hpp"
#include <algorithm>

namespace SplatPortEngine::Recompiler::Analysis::Detail {

using Ppc::Mnemonic;

bool CheckTailReturn(const FrameProofContext& Ctx, uint32_t EpiloguePc) {
    for (uint32_t Dist = 4; Dist <= 20; Dist += 4) {
        const auto Tail = Ctx.DecodeAt(EpiloguePc + Dist);
        if (!Tail) return false;
        if (Tail->MnemonicKind == Mnemonic::Blr && !Tail->Lk) return true;
        if (Tail->MnemonicKind == Mnemonic::Nop) continue;
        const bool Move = Tail->MnemonicKind == Mnemonic::Mr;
        const bool ImmOp = Tail->MnemonicKind == Mnemonic::Li || Tail->MnemonicKind == Mnemonic::Lis ||
                           Tail->MnemonicKind == Mnemonic::AddI || Tail->MnemonicKind == Mnemonic::AddIS;
        const auto Reg = SimpleDestinationReg(*Tail);
        if ((!Move && !ImmOp) || !Reg || (*Reg != 3 && *Reg != 4) || (Move ? Tail->Rd == 1 : Tail->Ra == 1))
            return false;
    }
    return false;
}

bool ScanPrologueSavesAndBody(FrameProofContext& Ctx, uint8_t CaptureReg, uint32_t& OutProofPc) {
    OutProofPc = Ctx.Start;

    const auto Prev = Ctx.Start >= Ctx.Section.Address + 4 ? Ctx.DecodeAt(Ctx.Start - 4) : std::nullopt;
    if (Ctx.Start != Ctx.Section.Address && !Ctx.EntryReferences.contains(Ctx.Start) &&
        (!Prev || Prev->MnemonicKind != Mnemonic::Blr || Prev->Lk))
        return false;
    if (Ctx.Frame < 8 || (Ctx.Frame & 3)) return false;

    auto RecordSaves = [&](unsigned First, int32_t Imm) {
        if (First < 14) return false;
        for (unsigned Reg = First; Reg < 32; ++Reg) {
            const int32_t Slot = Imm + int32_t(4 * (Reg - First));
            if (Slot < 8 || Slot >= Ctx.Frame || (Slot & 3) || Ctx.Slots[Reg] != -1 ||
                std::find(Ctx.Slots.begin(), Ctx.Slots.end(), Slot) != Ctx.Slots.end())
                return false;
            Ctx.Slots[Reg] = Slot;
            Ctx.SavedMask |= uint32_t{1} << Reg;
        }
        return true;
    };

    for (uint32_t Pc = Ctx.StackPc + 4; Pc <= Ctx.StackPc + 32; Pc += 4) {
        OutProofPc = Pc;
        const auto Insn = Ctx.DecodeAt(Pc);
        if (!Insn || Ctx.LocalTargets.contains(Pc) || (Pc != Ctx.Start && Ctx.EntryReferences.contains(Pc)))
            return false;
        if (Insn->MnemonicKind == Mnemonic::Stmw && Insn->Ra == 1) {
            if (!RecordSaves(Insn->Rd, Insn->Imm)) return false;
        } else if (Insn->MnemonicKind == Mnemonic::Stw && Insn->Ra == 1) {
            if (Insn->Rd == CaptureReg && Insn->Imm == Ctx.LrSlot) {
                Ctx.Body = Pc + 4;
                break;
            }
            if (Insn->Rd < 14 || Insn->Imm < 8 || Insn->Imm >= Ctx.Frame || (Insn->Imm & 3) ||
                Ctx.Slots[Insn->Rd] != -1 ||
                std::find(Ctx.Slots.begin(), Ctx.Slots.end(), Insn->Imm) != Ctx.Slots.end())
                return false;
            Ctx.Slots[Insn->Rd] = Insn->Imm;
            Ctx.SavedMask |= uint32_t{1} << Insn->Rd;
        } else if (Insn->MnemonicKind != Mnemonic::Nop && !IsCompareMnemonic(Insn->MnemonicKind)) {
            const auto Reg = SimpleDestinationReg(*Insn);
            if (!Reg || Insn->MnemonicKind == Mnemonic::Lwz || Insn->MnemonicKind == Mnemonic::LwzX ||
                Insn->MnemonicKind == Mnemonic::Rlwinm || Insn->MnemonicKind == Mnemonic::AddIC || *Reg == 1 ||
                *Reg == CaptureReg || (*Reg >= 14 && !(Ctx.SavedMask & (uint32_t{1} << *Reg))))
                return false;
        }
    }
    if (!Ctx.Body || Ctx.LocalTargets.contains(Ctx.StackPc)) return false;

    for (auto Next = Ctx.DecodeAt(Ctx.Body);
         Next && Next->MnemonicKind == Mnemonic::Stmw && Next->Ra == 1 && !Ctx.LocalTargets.contains(Ctx.Body) &&
         !Ctx.EntryReferences.contains(Ctx.Body);
         Next = Ctx.DecodeAt(Ctx.Body)) {
        OutProofPc = Ctx.Body;
        if (!RecordSaves(Next->Rd, Next->Imm)) return false;
        Ctx.Body += 4;
    }
    return true;
}

} // namespace SplatPortEngine::Recompiler::Analysis::Detail
