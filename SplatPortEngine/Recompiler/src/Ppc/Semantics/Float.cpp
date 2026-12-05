#include "Ppc/Semantics.hpp"

namespace SplatPortEngine::Recompiler::Ppc {

using namespace Ir;

bool LowerFloat(const Instruction& Insn, IrBuilder& B, IrFunction& F) {
    const uint32_t Ga = Insn.Addr;
    switch (Insn.MnemonicKind) {
    case Mnemonic::FMr: B.Emit(Opcode::Move, VReg::Fpr(Insn.Rd), {Reg(VReg::Fpr(Insn.Rb))}, Ga); return true;
    case Mnemonic::FAbs: B.Emit(Opcode::FAbs, VReg::Fpr(Insn.Rd), {Reg(VReg::Fpr(Insn.Rb))}, Ga); return true;
    case Mnemonic::FNAbs: {
        const VReg Tmp = F.AllocTemp();
        B.Emit(Opcode::FAbs, Tmp, {Reg(VReg::Fpr(Insn.Rb))}, Ga);
        B.Emit(Opcode::FNeg, VReg::Fpr(Insn.Rd), {Reg(Tmp)}, Ga);
        return true;
    }
    case Mnemonic::FNeg: B.Emit(Opcode::FNeg, VReg::Fpr(Insn.Rd), {Reg(VReg::Fpr(Insn.Rb))}, Ga); return true;

    case Mnemonic::FAdd:
    case Mnemonic::FAddS:
        B.Emit(Opcode::FAdd, VReg::Fpr(Insn.Rd), {Reg(VReg::Fpr(Insn.Ra)), Reg(VReg::Fpr(Insn.Rb))}, Ga);
        return true;
    case Mnemonic::FSub:
    case Mnemonic::FSubS:
        B.Emit(Opcode::FSub, VReg::Fpr(Insn.Rd), {Reg(VReg::Fpr(Insn.Ra)), Reg(VReg::Fpr(Insn.Rb))}, Ga);
        return true;
    case Mnemonic::FMul:
    case Mnemonic::FMulS:
        B.Emit(Opcode::FMul, VReg::Fpr(Insn.Rd), {Reg(VReg::Fpr(Insn.Ra)), Reg(VReg::Fpr(Insn.RcReg))}, Ga);
        return true;
    case Mnemonic::FDiv:
    case Mnemonic::FDivS:
        B.Emit(Opcode::FDiv, VReg::Fpr(Insn.Rd), {Reg(VReg::Fpr(Insn.Ra)), Reg(VReg::Fpr(Insn.Rb))}, Ga);
        return true;
    case Mnemonic::FSqrt:
    case Mnemonic::FSqrtS: B.Emit(Opcode::FSqrt, VReg::Fpr(Insn.Rd), {Reg(VReg::Fpr(Insn.Rb))}, Ga); return true;

    case Mnemonic::FMAdd:
    case Mnemonic::FMAddS:
        B.Emit(Opcode::FMadd, VReg::Fpr(Insn.Rd),
               {Reg(VReg::Fpr(Insn.Ra)), Reg(VReg::Fpr(Insn.RcReg)), Reg(VReg::Fpr(Insn.Rb))}, Ga);
        return true;
    case Mnemonic::FMSub:
    case Mnemonic::FMSubS:
        B.Emit(Opcode::FMsub, VReg::Fpr(Insn.Rd),
               {Reg(VReg::Fpr(Insn.Ra)), Reg(VReg::Fpr(Insn.RcReg)), Reg(VReg::Fpr(Insn.Rb))}, Ga);
        return true;
    case Mnemonic::FNMAdd:
    case Mnemonic::FNMAddS:
        B.Emit(Opcode::FNmadd, VReg::Fpr(Insn.Rd),
               {Reg(VReg::Fpr(Insn.Ra)), Reg(VReg::Fpr(Insn.RcReg)), Reg(VReg::Fpr(Insn.Rb))}, Ga);
        return true;
    case Mnemonic::FNMSub:
    case Mnemonic::FNMSubS:
        B.Emit(Opcode::FNmsub, VReg::Fpr(Insn.Rd),
               {Reg(VReg::Fpr(Insn.Ra)), Reg(VReg::Fpr(Insn.RcReg)), Reg(VReg::Fpr(Insn.Rb))}, Ga);
        return true;

    case Mnemonic::FRsp: B.Emit(Opcode::FCvtPrecision, VReg::Fpr(Insn.Rd), {Reg(VReg::Fpr(Insn.Rb))}, Ga); return true;
    case Mnemonic::FCtiwZ:
        B.Emit(Opcode::FCvtToIntZero, VReg::Fpr(Insn.Rd), {Reg(VReg::Fpr(Insn.Rb)), Imm(Insn.Rc ? 1u : 0u)}, Ga);
        return true;
    case Mnemonic::FCtiw: B.Emit(Opcode::FCvtToInt, VReg::Fpr(Insn.Rd), {Reg(VReg::Fpr(Insn.Rb))}, Ga); return true;

    case Mnemonic::FRes: {
        const VReg One = F.AllocTemp();
        B.Emit(Opcode::FCvtFromInt, One, {Imm(1)}, Ga);
        B.Emit(Opcode::FDiv, VReg::Fpr(Insn.Rd), {Reg(One), Reg(VReg::Fpr(Insn.Rb))}, Ga);
        return true;
    }
    case Mnemonic::FRSqrtE: {
        const VReg Sq = F.AllocTemp();
        B.Emit(Opcode::FSqrt, Sq, {Reg(VReg::Fpr(Insn.Rb))}, Ga);
        const VReg One = F.AllocTemp();
        B.Emit(Opcode::FCvtFromInt, One, {Imm(1)}, Ga);
        B.Emit(Opcode::FDiv, VReg::Fpr(Insn.Rd), {Reg(One), Reg(Sq)}, Ga);
        return true;
    }
    case Mnemonic::FSel:
        if (Insn.Rc) {
            B.CreateNop(Ga);
            return true;
        }
        B.Emit(Opcode::FSelect, VReg::Fpr(Insn.Rd),
               {Reg(VReg::Fpr(Insn.Ra)), Reg(VReg::Fpr(Insn.RcReg)), Reg(VReg::Fpr(Insn.Rb))}, Ga);
        return true;

    default: B.CreateNop(Ga); return true;
    }
}

} // namespace SplatPortEngine::Recompiler::Ppc
