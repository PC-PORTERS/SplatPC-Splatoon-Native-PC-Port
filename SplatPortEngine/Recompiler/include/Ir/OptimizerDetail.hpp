#pragma once

#include "Ir/IrOptimizer.hpp"

#include <optional>
#include <vector>

namespace SplatPortEngine::Recompiler::Ir::Detail {

bool IsDroppable(Opcode Op);
bool IsShareable(Opcode Op);
bool IsFoldable(Opcode Op);
std::optional<uint64_t> FoldConstants(Opcode Op, const std::vector<uint64_t>& Args);
void RunSimplifier(IrFunction& Func);
void FuseCompareBranches(IrFunction& Func);

} // namespace SplatPortEngine::Recompiler::Ir::Detail
