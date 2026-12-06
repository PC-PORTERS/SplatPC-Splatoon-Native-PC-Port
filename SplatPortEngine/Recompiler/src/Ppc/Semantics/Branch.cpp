#include "Ppc/Semantics.hpp"

namespace SplatPortEngine::Recompiler::Ppc {

using namespace Ir;

bool LowerBranch(const Instruction& Insn, IrBuilder& B, IrFunction& F) {
    const uint32_t Ga = Insn.Addr;

    if (Insn.IsReturn()) {
        if (Insn.Lk) B.EmitVoid(Opcode::IndirectCall, {}, Ga);
        B.CreateReturn(Ga);
        return true;
    }

    if (Insn.MnemonicKind == Mnemonic::Bctr || Insn.MnemonicKind == Mnemonic::BctrL) {
        B.EmitVoid(Insn.Lk ? Opcode::IndirectCall : Opcode::IndirectJump, {}, Ga);
        return true;
    }

    if (Insn.MnemonicKind == Mnemonic::B || Insn.MnemonicKind == Mnemonic::Ba || Insn.MnemonicKind == Mnemonic::Bl ||
        Insn.MnemonicKind == Mnemonic::Bla) {
        B.EmitVoid(Insn.Lk ? Opcode::Call : Opcode::Jump, {Imm(Insn.Target)}, Ga);
        return true;
    }

    const bool NoCrTest = (Insn.Bo >> 4) & 1;
    const bool CrSense = (Insn.Bo >> 3) & 1;
    const bool NoCtrTest = (Insn.Bo >> 2) & 1;

    if (Insn.MnemonicKind == Mnemonic::Bclr || Insn.MnemonicKind == Mnemonic::BclrL) {
        if (Insn.Lk) B.EmitVoid(Opcode::IndirectCall, {}, Ga);
        if (NoCrTest && NoCtrTest) {
            B.CreateReturn(Ga);
        } else if (!NoCrTest && NoCtrTest) {
            const uint32_t CrField = Insn.Bi / 4;
            const uint32_t BitPos = 3u - (Insn.Bi % 4u);
            const VReg Shifted = F.AllocTemp();
            B.Emit(Opcode::Shr, Shifted, {Reg(VReg::Cr(CrField)), Imm(BitPos)}, Ga);
            const VReg BitVal = F.AllocTemp();
            B.Emit(Opcode::And, BitVal, {Reg(Shifted), Imm(1u)}, Ga);
            if (CrSense) {
                B.EmitVoid(Opcode::ConditionalReturn, {Reg(BitVal), Imm(Ga + 4)}, Ga);
            } else {
                const VReg Inv = F.AllocTemp();
                B.Emit(Opcode::Xor, Inv, {Reg(BitVal), Imm(1u)}, Ga);
                B.EmitVoid(Opcode::ConditionalReturn, {Reg(Inv), Imm(Ga + 4)}, Ga);
            }
        } else {
            B.CreateReturn(Ga);
        }
        return true;
    }

    // Linked conditional branches stay in the current basic block and resume at PC+4.
    if (Insn.Lk) {
        const VReg Taken = F.AllocTemp();
        B.Emit(Opcode::Move, Taken, {Imm(1u)}, Ga);
        if (!NoCrTest) {
            const VReg Shifted = F.AllocTemp();
            const VReg BitReg = F.AllocTemp();
            B.Emit(Opcode::Shr, Shifted, {Reg(VReg::Cr(Insn.Bi / 4)), Imm(3u - Insn.Bi % 4u)}, Ga);
            B.Emit(Opcode::And, BitReg, {Reg(Shifted), Imm(1u)}, Ga);
            if (!CrSense) B.Emit(Opcode::Xor, BitReg, {Reg(BitReg), Imm(1u)}, Ga);
            B.Emit(Opcode::And, Taken, {Reg(Taken), Reg(BitReg)}, Ga);
        }
        if (!NoCtrTest) {
            B.Emit(Opcode::Sub, VReg::Ctr(), {Reg(VReg::Ctr()), Imm(1u)}, Ga);
            const VReg Cmp = F.AllocTemp();
            const VReg Shifted = F.AllocTemp();
            const VReg BitReg = F.AllocTemp();
            B.Emit(Opcode::CmpUnsigned, Cmp, {Reg(VReg::Ctr()), Imm(0u)}, Ga);
            B.Emit(Opcode::Shr, Shifted, {Reg(Cmp), Imm(2u)}, Ga);
            B.Emit(Opcode::And, BitReg, {Reg(Shifted), Imm(1u)}, Ga);
            if (Insn.Bo & 2u) B.Emit(Opcode::Xor, BitReg, {Reg(BitReg), Imm(1u)}, Ga);
            B.Emit(Opcode::And, Taken, {Reg(Taken), Reg(BitReg)}, Ga);
        }
        B.EmitVoid(Opcode::ConditionalCall, {Reg(Taken), Imm(Insn.Target)}, Ga);
        return true;
    }

    if (!NoCrTest) {
        const uint32_t CrField = Insn.Bi / 4;
        const uint32_t BitPos = 3u - (Insn.Bi % 4u);
        const VReg Shifted = F.AllocTemp();
        B.Emit(Opcode::Shr, Shifted, {Reg(VReg::Cr(CrField)), Imm(BitPos)}, Ga);
        const VReg BitVal = F.AllocTemp();
        B.Emit(Opcode::And, BitVal, {Reg(Shifted), Imm(1u)}, Ga);

        const uint32_t TakenTarget = Insn.Target;
        const uint32_t Fallthrough = Ga + 4;
        B.EmitVoid(Opcode::Branch,
                   {Reg(BitVal), Imm(CrSense ? TakenTarget : Fallthrough), Imm(CrSense ? Fallthrough : TakenTarget)},
                   Ga);
    } else if (!NoCtrTest) {
        const bool CtrZeroSense = (Insn.Bo >> 1) & 1;
        B.Emit(Opcode::Sub, VReg::Ctr(), {Reg(VReg::Ctr()), Imm(1u)}, Ga);
        const VReg Cmp = F.AllocTemp();
        B.Emit(Opcode::CmpUnsigned, Cmp, {Reg(VReg::Ctr()), Imm(0u)}, Ga);
        const VReg CondShifted = F.AllocTemp();
        B.Emit(Opcode::Shr, CondShifted, {Reg(Cmp), Imm(2u)}, Ga);
        const VReg CondBit = F.AllocTemp();
        B.Emit(Opcode::And, CondBit, {Reg(CondShifted), Imm(1u)}, Ga);

        const uint32_t TakenTarget = Insn.Target;
        const uint32_t Fallthrough = Ga + 4;
        B.EmitVoid(Opcode::Branch,
                   {Reg(CondBit), Imm(!CtrZeroSense ? TakenTarget : Fallthrough),
                    Imm(!CtrZeroSense ? Fallthrough : TakenTarget)},
                   Ga);
    } else {
        B.EmitVoid(Opcode::Jump, {Imm(Insn.Target)}, Ga);
    }

    return true;
}

} // namespace SplatPortEngine::Recompiler::Ppc
