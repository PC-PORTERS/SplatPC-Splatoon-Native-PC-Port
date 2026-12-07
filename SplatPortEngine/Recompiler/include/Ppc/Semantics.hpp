#pragma once

#include "Ir/IrBuilder.hpp"
#include "Ir/IrModule.hpp"
#include "Ir/IrTypes.hpp"
#include "Ppc/Decoder.hpp"

namespace SplatPortEngine::Recompiler::Ppc {

bool LowerToIr(const Instruction& Insn, Ir::IrBuilder& Builder, Ir::IrFunction& Func);
bool LowerInteger(const Instruction& Insn, Ir::IrBuilder& Builder, Ir::IrFunction& Func);
bool LowerFloat(const Instruction& Insn, Ir::IrBuilder& Builder, Ir::IrFunction& Func);
bool LowerLoad(const Instruction& Insn, Ir::IrBuilder& Builder, Ir::IrFunction& Func);
bool LowerStore(const Instruction& Insn, Ir::IrBuilder& Builder, Ir::IrFunction& Func);
bool LowerBranch(const Instruction& Insn, Ir::IrBuilder& Builder, Ir::IrFunction& Func);
bool LowerCompare(const Instruction& Insn, Ir::IrBuilder& Builder, Ir::IrFunction& Func);
bool LowerSpr(const Instruction& Insn, Ir::IrBuilder& Builder, Ir::IrFunction& Func);
bool LowerRotate(const Instruction& Insn, Ir::IrBuilder& Builder, Ir::IrFunction& Func);

} // namespace SplatPortEngine::Recompiler::Ppc
