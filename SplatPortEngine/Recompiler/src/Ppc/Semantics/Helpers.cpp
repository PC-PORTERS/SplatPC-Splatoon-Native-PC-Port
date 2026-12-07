#include "Ppc/SemanticsDetail.hpp"

namespace SplatPortEngine::Recompiler::Ppc::Detail {

using namespace Ir;

// Architectural integer CR writes also copy XER.SO.
void EmitCrSo(VReg Field, IrBuilder& Builder, uint32_t GuestAddr) {
    const VReg So = Builder.CreateMove(VReg::Xer(), GuestAddr);
    Builder.Emit(Opcode::Shr, So, {Reg(So), Imm(31)}, GuestAddr);
    Builder.Emit(Opcode::Or, Field, {Reg(Field), Reg(So)}, GuestAddr);
}

void EmitRc(VReg Res, IrBuilder& Builder, uint32_t GuestAddr) {
    Builder.Emit(Opcode::CmpSigned, VReg::Cr(0), {Reg(Res), Imm(0)}, GuestAddr);
    EmitCrSo(VReg::Cr(0), Builder, GuestAddr);
}

void EmitCarrySum(const Instruction& Insn, IrBuilder& Builder, IrFunction& Func, IrOperand Lhs, IrOperand Rhs,
                  bool Complement, bool CarryIn, uint32_t FixedCarry) {
    const uint32_t Ga = Insn.Addr;
    auto Temp = [&](Opcode Op, std::vector<IrOperand> Args) {
        const VReg Value = Func.AllocTemp();
        Builder.Emit(Op, Value, std::move(Args), Ga);
        return Value;
    };

    const VReg A = Temp(Complement ? Opcode::Not : Opcode::Move, {std::move(Lhs)});
    const VReg C = CarryIn ? Temp(Opcode::And, {Reg(Temp(Opcode::Shr, {Reg(VReg::Xer()), Imm(29)})), Imm(1)})
                           : Temp(Opcode::Move, {Imm(FixedCarry)});
    const VReg Result = Temp(Opcode::AddCarryIn, {Reg(A), Rhs, Reg(C)});
    const VReg Carry = Temp(Opcode::CarryFromAdd, {Reg(A), Rhs, Reg(C)});

    VReg Xer = Temp(Opcode::And, {Reg(VReg::Xer()), Imm(~0x20000000u)});
    Xer = Temp(Opcode::Or, {Reg(Xer), Reg(Temp(Opcode::Shl, {Reg(Carry), Imm(29)}))});

    const bool XoForm = (Insn.Word >> 26) == 31;
    if (XoForm && Insn.Oe) {
        const VReg SameSign = Temp(Opcode::Not, {Reg(Temp(Opcode::Xor, {Reg(A), Rhs}))});
        const VReg ChangedSign = Temp(Opcode::Xor, {Reg(A), Reg(Result)});
        VReg Ov = Temp(Opcode::And, {Reg(SameSign), Reg(ChangedSign)});
        Ov = Temp(Opcode::Shr, {Reg(Ov), Imm(31)});
        Xer = Temp(Opcode::And, {Reg(Xer), Imm(~0x40000000u)});
        Xer = Temp(Opcode::Or, {Reg(Xer), Reg(Temp(Opcode::Shl, {Reg(Ov), Imm(30)}))});
        Xer = Temp(Opcode::Or, {Reg(Xer), Reg(Temp(Opcode::Shl, {Reg(Ov), Imm(31)}))});
    }

    Builder.Emit(Opcode::Move, VReg::Xer(), {Reg(Xer)}, Ga);
    Builder.Emit(Opcode::Move, VReg::Gpr(Insn.Rd), {Reg(Result)}, Ga);
    if (Insn.Rc) {
        EmitRc(VReg::Gpr(Insn.Rd), Builder, Ga);
        const VReg So = Temp(Opcode::Shr, {Reg(VReg::Xer()), Imm(31)});
        Builder.Emit(Opcode::Or, VReg::Cr(0), {Reg(VReg::Cr(0)), Reg(So)}, Ga);
    }
}

} // namespace SplatPortEngine::Recompiler::Ppc::Detail
