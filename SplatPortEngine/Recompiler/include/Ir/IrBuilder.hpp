#pragma once

#include "Ir/IrModule.hpp"
#include <cassert>

namespace SplatPortEngine::Recompiler::Ir {

class IrBuilder {
public:
    explicit IrBuilder(IrFunction& InFunc) : Func(InFunc) {}

    void SetInsertPoint(uint32_t BlockId) {
        Block = Func.BlockById(BlockId);
        assert(Block && "block not found");
    }

    void SetInsertPoint(BasicBlock& InBlock) { Block = &InBlock; }

    BasicBlock& CurrentBlock() {
        assert(Block && "no insert point");
        return *Block;
    }

    VReg CreateMove(VReg Src, uint32_t GuestAddr = 0) {
        VReg Dst = Func.AllocTemp();
        Emit(Opcode::Move, Dst, {Reg(Src)}, GuestAddr);
        return Dst;
    }

    VReg CreateAdd(IrOperand Lhs, IrOperand Rhs, uint32_t GuestAddr = 0) {
        VReg Dst = Func.AllocTemp();
        Emit(Opcode::Add, Dst, {std::move(Lhs), std::move(Rhs)}, GuestAddr);
        return Dst;
    }

    VReg CreateSub(IrOperand Lhs, IrOperand Rhs, uint32_t GuestAddr = 0) {
        VReg Dst = Func.AllocTemp();
        Emit(Opcode::Sub, Dst, {std::move(Lhs), std::move(Rhs)}, GuestAddr);
        return Dst;
    }

    VReg CreateLoad32(IrOperand AddrOp, uint32_t GuestAddr = 0) {
        VReg Dst = Func.AllocTemp();
        Emit(Opcode::Load32, Dst, {std::move(AddrOp)}, GuestAddr);
        return Dst;
    }

    void CreateStore32(IrOperand Val, IrOperand AddrOp, uint32_t GuestAddr = 0) {
        EmitVoid(Opcode::Store32, {std::move(Val), std::move(AddrOp)}, GuestAddr);
    }

    void CreateJump(uint32_t TargetBlockId, uint32_t GuestAddr = 0) {
        EmitVoid(Opcode::Jump, {Label(TargetBlockId)}, GuestAddr);
    }

    void CreateBranch(IrOperand Cond, uint32_t TrueId, uint32_t FalseId, uint32_t GuestAddr = 0) {
        EmitVoid(Opcode::Branch, {std::move(Cond), Label(TrueId), Label(FalseId)}, GuestAddr);
    }

    void CreateReturn(uint32_t GuestAddr = 0) { EmitVoid(Opcode::Return, {}, GuestAddr); }
    void CreateNop(uint32_t GuestAddr = 0) { EmitVoid(Opcode::Nop, {}, GuestAddr); }

    void Emit(Opcode Op, VReg Dst, std::vector<IrOperand> Ops, uint32_t Ga = 0) {
        assert(Block);
        Block->Append(IrInstr(Op, Dst, std::move(Ops), Ga));
    }

    void EmitVoid(Opcode Op, std::vector<IrOperand> Ops, uint32_t Ga = 0) {
        assert(Block);
        Block->Append(IrInstr(Op, std::nullopt, std::move(Ops), Ga));
    }

private:
    IrFunction& Func;
    BasicBlock* Block{nullptr};
};

} // namespace SplatPortEngine::Recompiler::Ir
