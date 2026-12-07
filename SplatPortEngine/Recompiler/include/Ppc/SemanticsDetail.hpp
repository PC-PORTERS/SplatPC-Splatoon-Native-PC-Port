#pragma once

#include "Ppc/Semantics.hpp"

namespace SplatPortEngine::Recompiler::Ppc::Detail {

void EmitCrSo(Ir::VReg Field, Ir::IrBuilder& Builder, uint32_t GuestAddr);
void EmitRc(Ir::VReg Res, Ir::IrBuilder& Builder, uint32_t GuestAddr);
void EmitCarrySum(const Instruction& Insn, Ir::IrBuilder& Builder, Ir::IrFunction& Func, Ir::IrOperand Lhs,
                  Ir::IrOperand Rhs, bool Complement, bool CarryIn, uint32_t FixedCarry = 0);
bool LowerIntegerLogicalAndSpr(const Instruction& Insn, Ir::IrBuilder& B, Ir::IrFunction& F);

} // namespace SplatPortEngine::Recompiler::Ppc::Detail
