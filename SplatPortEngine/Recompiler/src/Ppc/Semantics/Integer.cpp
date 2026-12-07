#include "Ppc/SemanticsDetail.hpp"

namespace SplatPortEngine::Recompiler::Ppc {

using namespace Ir;

bool LowerInteger(const Instruction& Insn, IrBuilder& B, IrFunction& F) {
    const uint32_t Ga = Insn.Addr;
    switch (Insn.MnemonicKind) {
    case Mnemonic::Nop: B.CreateNop(Ga); return true;
    case Mnemonic::Li:
        B.Emit(Opcode::Move, VReg::Gpr(Insn.Rd), {Imm(static_cast<uint32_t>(Insn.Imm))}, Ga);
        return true;
    case Mnemonic::Lis:
        B.Emit(Opcode::Move, VReg::Gpr(Insn.Rd), {Imm(static_cast<uint32_t>(Insn.Imm) << 16)}, Ga);
        return true;

    case Mnemonic::Mr:
        B.Emit(Opcode::Move, VReg::Gpr(Insn.Ra), {Reg(VReg::Gpr(Insn.Rd))}, Ga);
        if (Insn.Rc) Detail::EmitRc(VReg::Gpr(Insn.Ra), B, Ga);
        return true;

    case Mnemonic::Not:
        B.Emit(Opcode::Not, VReg::Gpr(Insn.Ra), {Reg(VReg::Gpr(Insn.Rd))}, Ga);
        if (Insn.Rc) Detail::EmitRc(VReg::Gpr(Insn.Ra), B, Ga);
        return true;

    case Mnemonic::AddI:
        B.Emit(Opcode::Add, VReg::Gpr(Insn.Rd), {Reg(VReg::Gpr(Insn.Ra)), Imm(static_cast<uint32_t>(Insn.Imm))}, Ga);
        return true;
    case Mnemonic::AddIS:
        B.Emit(Opcode::Add, VReg::Gpr(Insn.Rd), {Reg(VReg::Gpr(Insn.Ra)), Imm(static_cast<uint32_t>(Insn.Imm) << 16)},
               Ga);
        return true;
    case Mnemonic::AddIC:
        Detail::EmitCarrySum(Insn, B, F, Reg(VReg::Gpr(Insn.Ra)), Imm(static_cast<uint32_t>(Insn.Imm)), false, false);
        return true;

    case Mnemonic::Add:
        B.Emit(Opcode::Add, VReg::Gpr(Insn.Rd), {Reg(VReg::Gpr(Insn.Ra)), Reg(VReg::Gpr(Insn.Rb))}, Ga);
        if (Insn.Rc) Detail::EmitRc(VReg::Gpr(Insn.Rd), B, Ga);
        return true;

    case Mnemonic::AddC:
        Detail::EmitCarrySum(Insn, B, F, Reg(VReg::Gpr(Insn.Ra)), Reg(VReg::Gpr(Insn.Rb)), false, false);
        return true;

    case Mnemonic::AddE:
        Detail::EmitCarrySum(Insn, B, F, Reg(VReg::Gpr(Insn.Ra)), Reg(VReg::Gpr(Insn.Rb)), false, true);
        return true;

    case Mnemonic::AddME: Detail::EmitCarrySum(Insn, B, F, Reg(VReg::Gpr(Insn.Ra)), Imm(~0u), false, true); return true;

    case Mnemonic::AddZE: Detail::EmitCarrySum(Insn, B, F, Reg(VReg::Gpr(Insn.Ra)), Imm(0), false, true); return true;

    case Mnemonic::SubF:
        B.Emit(Opcode::Sub, VReg::Gpr(Insn.Rd), {Reg(VReg::Gpr(Insn.Rb)), Reg(VReg::Gpr(Insn.Ra))}, Ga);
        if (Insn.Rc) Detail::EmitRc(VReg::Gpr(Insn.Rd), B, Ga);
        return true;

    case Mnemonic::SubFIC:
        Detail::EmitCarrySum(Insn, B, F, Reg(VReg::Gpr(Insn.Ra)), Imm(static_cast<uint32_t>(Insn.Imm)), true, false, 1);
        return true;

    case Mnemonic::SubFC:
        Detail::EmitCarrySum(Insn, B, F, Reg(VReg::Gpr(Insn.Ra)), Reg(VReg::Gpr(Insn.Rb)), true, false, 1);
        return true;

    case Mnemonic::SubFE:
        Detail::EmitCarrySum(Insn, B, F, Reg(VReg::Gpr(Insn.Ra)), Reg(VReg::Gpr(Insn.Rb)), true, true);
        return true;

    case Mnemonic::SubFME: Detail::EmitCarrySum(Insn, B, F, Reg(VReg::Gpr(Insn.Ra)), Imm(~0u), true, true); return true;

    case Mnemonic::SubFZE: Detail::EmitCarrySum(Insn, B, F, Reg(VReg::Gpr(Insn.Ra)), Imm(0), true, true); return true;

    case Mnemonic::Neg:
        B.Emit(Opcode::Neg, VReg::Gpr(Insn.Rd), {Reg(VReg::Gpr(Insn.Ra))}, Ga);
        if (Insn.Rc) Detail::EmitRc(VReg::Gpr(Insn.Rd), B, Ga);
        return true;

    case Mnemonic::MullI:
        B.Emit(Opcode::Mul, VReg::Gpr(Insn.Rd), {Reg(VReg::Gpr(Insn.Ra)), Imm(static_cast<uint32_t>(Insn.Imm))}, Ga);
        return true;
    case Mnemonic::MullW:
        B.Emit(Opcode::Mul, VReg::Gpr(Insn.Rd), {Reg(VReg::Gpr(Insn.Ra)), Reg(VReg::Gpr(Insn.Rb))}, Ga);
        if (Insn.Rc) Detail::EmitRc(VReg::Gpr(Insn.Rd), B, Ga);
        return true;

    case Mnemonic::MulHW:
        B.Emit(Opcode::MulHigh, VReg::Gpr(Insn.Rd), {Reg(VReg::Gpr(Insn.Ra)), Reg(VReg::Gpr(Insn.Rb))}, Ga);
        if (Insn.Rc) Detail::EmitRc(VReg::Gpr(Insn.Rd), B, Ga);
        return true;

    case Mnemonic::MulHWU:
        B.Emit(Opcode::MulHighU, VReg::Gpr(Insn.Rd), {Reg(VReg::Gpr(Insn.Ra)), Reg(VReg::Gpr(Insn.Rb))}, Ga);
        if (Insn.Rc) Detail::EmitRc(VReg::Gpr(Insn.Rd), B, Ga);
        return true;

    case Mnemonic::DivW:
        B.Emit(Opcode::Div, VReg::Gpr(Insn.Rd), {Reg(VReg::Gpr(Insn.Ra)), Reg(VReg::Gpr(Insn.Rb))}, Ga);
        if (Insn.Rc) Detail::EmitRc(VReg::Gpr(Insn.Rd), B, Ga);
        return true;

    case Mnemonic::DivWU:
        B.Emit(Opcode::DivU, VReg::Gpr(Insn.Rd), {Reg(VReg::Gpr(Insn.Ra)), Reg(VReg::Gpr(Insn.Rb))}, Ga);
        if (Insn.Rc) Detail::EmitRc(VReg::Gpr(Insn.Rd), B, Ga);
        return true;

    default: return Detail::LowerIntegerLogicalAndSpr(Insn, B, F);
    }
}

} // namespace SplatPortEngine::Recompiler::Ppc
