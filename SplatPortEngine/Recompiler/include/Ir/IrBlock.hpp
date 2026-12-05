#pragma once

#include "Ir/IrOpcode.hpp"
#include "Ir/IrOperands.hpp"
#include <cstdint>
#include <optional>
#include <vector>

namespace SplatPortEngine::Recompiler::Ir {

struct IrInstr {
    Opcode Op{Opcode::Nop};
    std::optional<VReg> Result{};
    std::vector<IrOperand> Operands{};
    uint32_t GuestAddr{0};

    IrInstr(Opcode InOp, std::optional<VReg> Dst, std::vector<IrOperand> Ops, uint32_t Addr = 0)
        : Op(InOp), Result(Dst), Operands(std::move(Ops)), GuestAddr(Addr) {}

    IrInstr() = default;
};

struct BasicBlock {
    uint32_t Id{0};
    uint32_t GuestStart{0};
    uint32_t GuestEnd{0};

    std::vector<IrInstr> Instrs{};
    std::vector<uint32_t> Successors{};
    std::vector<uint32_t> Predecessors{};

    bool IsEntry{false};
    bool IsExit{false};

    void Append(IrInstr Instr) { Instrs.push_back(std::move(Instr)); }
};

} // namespace SplatPortEngine::Recompiler::Ir
