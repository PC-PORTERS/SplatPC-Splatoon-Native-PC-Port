#include "Ppc/SemanticsDetail.hpp"

namespace SplatPortEngine::Recompiler::Ppc::Detail {

using namespace Ir;

bool LowerIntegerLogicalAndSpr(const Instruction& Insn, IrBuilder& B, IrFunction& F) {
    const uint32_t Ga = Insn.Addr;
    switch (Insn.MnemonicKind) {
    case Mnemonic::AndI:
        B.Emit(Opcode::And, VReg::Gpr(Insn.Ra), {Reg(VReg::Gpr(Insn.Rd)), Imm(Insn.Uimm)}, Ga);
        EmitRc(VReg::Gpr(Insn.Ra), B, Ga);
        return true;
    case Mnemonic::AndIS:
        B.Emit(Opcode::And, VReg::Gpr(Insn.Ra), {Reg(VReg::Gpr(Insn.Rd)), Imm(Insn.Uimm << 16)}, Ga);
        EmitRc(VReg::Gpr(Insn.Ra), B, Ga);
        return true;
    case Mnemonic::And:
        B.Emit(Opcode::And, VReg::Gpr(Insn.Ra), {Reg(VReg::Gpr(Insn.Rd)), Reg(VReg::Gpr(Insn.Rb))}, Ga);
        if (Insn.Rc) EmitRc(VReg::Gpr(Insn.Ra), B, Ga);
        return true;
    case Mnemonic::AndC: {
        const VReg NotB = F.AllocTemp();
        B.Emit(Opcode::Not, NotB, {Reg(VReg::Gpr(Insn.Rb))}, Ga);
        B.Emit(Opcode::And, VReg::Gpr(Insn.Ra), {Reg(VReg::Gpr(Insn.Rd)), Reg(NotB)}, Ga);
        if (Insn.Rc) EmitRc(VReg::Gpr(Insn.Ra), B, Ga);
        return true;
    }
    case Mnemonic::Nand: {
        const VReg Tmp = F.AllocTemp();
        B.Emit(Opcode::And, Tmp, {Reg(VReg::Gpr(Insn.Rd)), Reg(VReg::Gpr(Insn.Rb))}, Ga);
        B.Emit(Opcode::Not, VReg::Gpr(Insn.Ra), {Reg(Tmp)}, Ga);
        if (Insn.Rc) EmitRc(VReg::Gpr(Insn.Ra), B, Ga);
        return true;
    }

    case Mnemonic::OrI:
        B.Emit(Opcode::Or, VReg::Gpr(Insn.Ra), {Reg(VReg::Gpr(Insn.Rd)), Imm(Insn.Uimm)}, Ga);
        return true;
    case Mnemonic::OrIS:
        B.Emit(Opcode::Or, VReg::Gpr(Insn.Ra), {Reg(VReg::Gpr(Insn.Rd)), Imm(Insn.Uimm << 16)}, Ga);
        return true;
    case Mnemonic::Or:
        B.Emit(Opcode::Or, VReg::Gpr(Insn.Ra), {Reg(VReg::Gpr(Insn.Rd)), Reg(VReg::Gpr(Insn.Rb))}, Ga);
        if (Insn.Rc) EmitRc(VReg::Gpr(Insn.Ra), B, Ga);
        return true;
    case Mnemonic::OrC: {
        const VReg NotB = F.AllocTemp();
        B.Emit(Opcode::Not, NotB, {Reg(VReg::Gpr(Insn.Rb))}, Ga);
        B.Emit(Opcode::Or, VReg::Gpr(Insn.Ra), {Reg(VReg::Gpr(Insn.Rd)), Reg(NotB)}, Ga);
        if (Insn.Rc) EmitRc(VReg::Gpr(Insn.Ra), B, Ga);
        return true;
    }
    case Mnemonic::Nor: {
        const VReg Tmp = F.AllocTemp();
        B.Emit(Opcode::Or, Tmp, {Reg(VReg::Gpr(Insn.Rd)), Reg(VReg::Gpr(Insn.Rb))}, Ga);
        B.Emit(Opcode::Not, VReg::Gpr(Insn.Ra), {Reg(Tmp)}, Ga);
        if (Insn.Rc) EmitRc(VReg::Gpr(Insn.Ra), B, Ga);
        return true;
    }

    case Mnemonic::XorI:
        B.Emit(Opcode::Xor, VReg::Gpr(Insn.Ra), {Reg(VReg::Gpr(Insn.Rd)), Imm(Insn.Uimm)}, Ga);
        return true;
    case Mnemonic::XorIS:
        B.Emit(Opcode::Xor, VReg::Gpr(Insn.Ra), {Reg(VReg::Gpr(Insn.Rd)), Imm(Insn.Uimm << 16)}, Ga);
        return true;
    case Mnemonic::Xor:
        B.Emit(Opcode::Xor, VReg::Gpr(Insn.Ra), {Reg(VReg::Gpr(Insn.Rd)), Reg(VReg::Gpr(Insn.Rb))}, Ga);
        if (Insn.Rc) EmitRc(VReg::Gpr(Insn.Ra), B, Ga);
        return true;
    case Mnemonic::Eqv: {
        const VReg Tmp = F.AllocTemp();
        B.Emit(Opcode::Xor, Tmp, {Reg(VReg::Gpr(Insn.Rd)), Reg(VReg::Gpr(Insn.Rb))}, Ga);
        B.Emit(Opcode::Not, VReg::Gpr(Insn.Ra), {Reg(Tmp)}, Ga);
        if (Insn.Rc) EmitRc(VReg::Gpr(Insn.Ra), B, Ga);
        return true;
    }

    case Mnemonic::ExtSB:
        B.Emit(Opcode::SignExtend, VReg::Gpr(Insn.Ra), {Reg(VReg::Gpr(Insn.Rd)), Imm(8)}, Ga);
        if (Insn.Rc) EmitRc(VReg::Gpr(Insn.Ra), B, Ga);
        return true;
    case Mnemonic::ExtSH:
        B.Emit(Opcode::SignExtend, VReg::Gpr(Insn.Ra), {Reg(VReg::Gpr(Insn.Rd)), Imm(16)}, Ga);
        if (Insn.Rc) EmitRc(VReg::Gpr(Insn.Ra), B, Ga);
        return true;
    case Mnemonic::CntLZW:
        B.Emit(Opcode::CountLeadingZeros, VReg::Gpr(Insn.Ra), {Reg(VReg::Gpr(Insn.Rd))}, Ga);
        if (Insn.Rc) EmitRc(VReg::Gpr(Insn.Ra), B, Ga);
        return true;

    case Mnemonic::MtLr: B.Emit(Opcode::Move, VReg::Lr(), {Reg(VReg::Gpr(Insn.Rd))}, Ga); return true;
    case Mnemonic::MfLr: B.Emit(Opcode::Move, VReg::Gpr(Insn.Rd), {Reg(VReg::Lr())}, Ga); return true;
    case Mnemonic::MtCtr: B.Emit(Opcode::Move, VReg::Ctr(), {Reg(VReg::Gpr(Insn.Rd))}, Ga); return true;
    case Mnemonic::MfCtr: B.Emit(Opcode::Move, VReg::Gpr(Insn.Rd), {Reg(VReg::Ctr())}, Ga); return true;
    case Mnemonic::MtXer: B.Emit(Opcode::Move, VReg::Xer(), {Reg(VReg::Gpr(Insn.Rd))}, Ga); return true;
    case Mnemonic::MfXer: B.Emit(Opcode::Move, VReg::Gpr(Insn.Rd), {Reg(VReg::Xer())}, Ga); return true;

    case Mnemonic::MfCr: {
        const VReg Acc = F.AllocTemp();
        B.Emit(Opcode::Move, Acc, {Imm(0u)}, Ga);
        for (uint32_t I = 0; I < 8; ++I) {
            const VReg FieldReg = F.AllocTemp();
            const VReg Shifted = F.AllocTemp();
            B.Emit(Opcode::And, FieldReg, {Reg(VReg::Cr(I)), Imm(0xFu)}, Ga);
            B.Emit(Opcode::Shl, Shifted, {Reg(FieldReg), Imm(28u - 4u * I)}, Ga);
            B.Emit(Opcode::Or, Acc, {Reg(Acc), Reg(Shifted)}, Ga);
        }
        B.Emit(Opcode::Move, VReg::Gpr(Insn.Rd), {Reg(Acc)}, Ga);
        return true;
    }
    case Mnemonic::MtCrf: {
        const uint32_t Fxm = (Insn.Word >> 12) & 0xFFu;
        for (uint32_t I = 0; I < 8; ++I) {
            if (!(Fxm & (0x80u >> I))) continue;
            const VReg Shifted = F.AllocTemp();
            B.Emit(Opcode::Shr, Shifted, {Reg(VReg::Gpr(Insn.Rd)), Imm(28u - 4u * I)}, Ga);
            B.Emit(Opcode::And, VReg::Cr(I), {Reg(Shifted), Imm(0xFu)}, Ga);
        }
        return true;
    }

    default: B.CreateNop(Ga); return true;
    }
}

} // namespace SplatPortEngine::Recompiler::Ppc::Detail
