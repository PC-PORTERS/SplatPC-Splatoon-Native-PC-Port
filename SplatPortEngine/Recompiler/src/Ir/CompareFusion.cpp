#include "Ir/OptimizerDetail.hpp"
#include <algorithm>
#include <optional>
#include <vector>

namespace SplatPortEngine::Recompiler::Ir::Detail {

static uint32_t CmpKind(Opcode Op) {
    switch (Op) {
    case Opcode::CmpSigned: return 0;
    case Opcode::CmpUnsigned: return 1;
    case Opcode::CmpFloat: return 2;
    default: return 3;
    }
}

static bool IsOpaque(Opcode Op) {
    switch (Op) {
    case Opcode::Call:
    case Opcode::ConditionalCall:
    case Opcode::IndirectCall:
    case Opcode::ConditionalCallCmp:
    case Opcode::LoadReserve32:
    case Opcode::StoreConditional32:
    case Opcode::PairedSingle:
    case Opcode::PairedFill:
    case Opcode::Trap: return true;
    default: return false;
    }
}

static bool DefinesReg(const IrInstr& Instr, const IrOperand& Opnd) {
    if (!Instr.Result) return false;
    const auto* R = std::get_if<RegOp>(&Opnd);
    return R && *Instr.Result == R->Reg;
}

static bool IsBit0Value(const std::vector<IrInstr>& Instrs, const IrOperand& Opnd, size_t Before) {
    if (const auto* ImmVal = std::get_if<ImmOp>(&Opnd)) return ImmVal->Value <= 1;
    const auto* R = std::get_if<RegOp>(&Opnd);
    if (!R || R->Reg.Kind != RegKind::Temp) return false;
    for (size_t K = Before; K-- > 0;) {
        const IrInstr& Def = Instrs[K];
        if (!Def.Result || *Def.Result != R->Reg) continue;
        if (Def.Op == Opcode::Shr && Def.Operands.size() == 2) {
            const auto* Src = std::get_if<RegOp>(&Def.Operands[0]);
            const auto* Amt = std::get_if<ImmOp>(&Def.Operands[1]);
            return Src && Src->Reg.Kind == RegKind::Xer && Amt && Amt->Value == 31;
        }
        if (Def.Op == Opcode::And && Def.Operands.size() == 2) {
            const auto* Mask = std::get_if<ImmOp>(&Def.Operands[1]);
            return Mask && Mask->Value == 1;
        }
        return false;
    }
    return false;
}

struct FusionMatch {
    Opcode CmpOp;
    IrOperand A, B;
    uint32_t Pred;
    size_t CmpIdx;
    std::vector<size_t> Consumed;
};

static std::optional<FusionMatch> MatchChain(const std::vector<IrInstr>& Instrs, size_t BranchIdx, VReg Cond) {
    FusionMatch Match{};
    size_t I = BranchIdx;
    VReg TestValue = Cond;

    if (I == 0) return std::nullopt;
    const IrInstr& XorDef = Instrs[I - 1];
    if (XorDef.Result && *XorDef.Result == TestValue && XorDef.Op == Opcode::Xor && XorDef.Operands.size() == 2) {
        const auto* ImmVal = std::get_if<ImmOp>(&XorDef.Operands[1]);
        const auto* Src = std::get_if<RegOp>(&XorDef.Operands[0]);
        if (!ImmVal || ImmVal->Value != 1 || !Src) return std::nullopt;
        Match.Pred = 0;
        Match.Consumed.push_back(I - 1);
        TestValue = Src->Reg;
        --I;
    } else {
        Match.Pred = 1;
    }

    if (I == 0) return std::nullopt;
    const IrInstr& AndDef = Instrs[I - 1];
    if (!AndDef.Result || *AndDef.Result != TestValue || AndDef.Op != Opcode::And || AndDef.Operands.size() != 2)
        return std::nullopt;
    {
        const auto* ImmVal = std::get_if<ImmOp>(&AndDef.Operands[1]);
        const auto* Src = std::get_if<RegOp>(&AndDef.Operands[0]);
        if (!ImmVal || ImmVal->Value != 1 || !Src) return std::nullopt;
        Match.Consumed.push_back(I - 1);
        TestValue = Src->Reg;
        --I;
    }

    if (I == 0) return std::nullopt;
    const IrInstr& ShrDef = Instrs[I - 1];
    if (!ShrDef.Result || *ShrDef.Result != TestValue || ShrDef.Op != Opcode::Shr || ShrDef.Operands.size() != 2)
        return std::nullopt;
    const auto* BitImm = std::get_if<ImmOp>(&ShrDef.Operands[1]);
    const auto* ShrSrc = std::get_if<RegOp>(&ShrDef.Operands[0]);
    if (!BitImm || !ShrSrc || BitImm->Value == 0 || BitImm->Value > 3) return std::nullopt;
    const uint32_t Bit = static_cast<uint32_t>(BitImm->Value);
    Match.Pred |= Bit << 1;
    Match.Consumed.push_back(I - 1);
    --I;

    const IrInstr* Cmp = nullptr;
    size_t CmpIdx = 0;
    if (ShrSrc->Reg.Kind == RegKind::Temp) {
        for (size_t K = I + 1; K-- > 0;) {
            const IrInstr& Def = Instrs[K];
            if (!Def.Result || *Def.Result != ShrSrc->Reg) continue;
            if (CmpKind(Def.Op) == 3) return std::nullopt;
            Cmp = &Def;
            CmpIdx = K;
            break;
        }
    } else if (ShrSrc->Reg.Kind == RegKind::Cr) {
        bool OrSkipped = false;
        for (size_t K = I + 1; K-- > 0;) {
            const IrInstr& Def = Instrs[K];
            if (!Def.Result || *Def.Result != ShrSrc->Reg) continue;
            if (CmpKind(Def.Op) != 3) {
                Cmp = &Def;
                CmpIdx = K;
                break;
            }
            if (!OrSkipped && Bit != 0 && Def.Op == Opcode::Or && Def.Operands.size() == 2 &&
                IsBit0Value(Instrs, Def.Operands[1], K)) {
                const auto* Dst = std::get_if<RegOp>(&Def.Operands[0]);
                if (Dst && Dst->Reg == ShrSrc->Reg) {
                    OrSkipped = true;
                    continue;
                }
            }
            return std::nullopt;
        }
    }
    if (!Cmp || Cmp->Operands.size() != 2) return std::nullopt;

    // Fused branches re-read compare operands at the branch point.
    for (size_t K = CmpIdx + 1; K < BranchIdx; ++K) {
        const IrInstr& Between = Instrs[K];
        if (std::find(Match.Consumed.begin(), Match.Consumed.end(), K) != Match.Consumed.end()) continue;
        if (IsOpaque(Between.Op)) return std::nullopt;
        if (DefinesReg(Between, Cmp->Operands[0]) || DefinesReg(Between, Cmp->Operands[1])) return std::nullopt;
    }

    Match.CmpOp = Cmp->Op;
    Match.A = Cmp->Operands[0];
    Match.B = Cmp->Operands[1];
    Match.Pred |= CmpKind(Cmp->Op) << 4;
    Match.CmpIdx = CmpIdx;
    return Match;
}

void FuseCompareBranches(IrFunction& Func) {
    for (auto& Block : Func.Blocks) {
        auto& Instrs = Block.Instrs;
        for (size_t I = 0; I < Instrs.size(); ++I) {
            IrInstr& Instr = Instrs[I];
            Opcode Fused = Opcode::Nop;
            switch (Instr.Op) {
            case Opcode::Branch: Fused = Opcode::BranchCmp; break;
            case Opcode::ConditionalReturn: Fused = Opcode::ConditionalReturnCmp; break;
            case Opcode::ConditionalCall: Fused = Opcode::ConditionalCallCmp; break;
            default: continue;
            }
            const auto* Cond = std::get_if<RegOp>(&Instr.Operands[0]);
            if (!Cond || Cond->Reg.Kind != RegKind::Temp) continue;
            auto Match = MatchChain(Instrs, I, Cond->Reg);
            if (!Match) continue;

            IrInstr Replacement;
            Replacement.Op = Fused;
            Replacement.GuestAddr = Instr.GuestAddr;
            Replacement.Operands.push_back(Match->A);
            Replacement.Operands.push_back(Match->B);
            for (size_t T = 1; T < Instr.Operands.size(); ++T) Replacement.Operands.push_back(Instr.Operands[T]);
            Replacement.Operands.push_back(Imm(Match->Pred));

            Instr = std::move(Replacement);
            for (size_t Idx : Match->Consumed) {
                Instrs[Idx].Op = Opcode::Nop;
                Instrs[Idx].Result.reset();
                Instrs[Idx].Operands.clear();
            }
        }
    }
}

} // namespace SplatPortEngine::Recompiler::Ir::Detail
