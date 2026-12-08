#include "Codegen/CppEmitter.hpp"
#include <cstdio>
#include <iomanip>

namespace SplatPortEngine::Recompiler::Codegen {
namespace Detail {

static std::string FusedCmpCondition(const std::string& A, const std::string& B, uint32_t Pred) {
    const uint32_t Kind = (Pred >> 4) & 3u, Bit = (Pred >> 1) & 7u, Sense = Pred & 1u;
    std::string Cmp;
    if (Kind == 0) {
        if (Bit == 3)
            Cmp = "((int32_t)" + A + " < (int32_t)" + B + ")";
        else if (Bit == 2)
            Cmp = "((int32_t)" + A + " > (int32_t)" + B + ")";
        else
            Cmp = "(" + A + " == " + B + ")";
    } else {
        if (Bit == 3)
            Cmp = "(" + A + " < " + B + ")";
        else if (Bit == 2)
            Cmp = "(" + A + " > " + B + ")";
        else
            Cmp = "(" + A + " == " + B + ")";
    }
    return Sense ? Cmp : "!(" + Cmp + ")";
}

static bool IsUnresolved(const std::string& Target) {
    return Target.rfind("_UNRESOLVED_", 0) == 0;
}

static uint32_t UnresolvedAddr(const std::string& Target) {
    return static_cast<uint32_t>(std::stoul(Target.substr(12), nullptr, 16));
}

} // namespace Detail

using namespace Ir;

std::string CppEmitter::ResolveTarget(const IrInstr& Instr, size_t Index) const {
    if (Index >= Instr.Operands.size()) return "/*missing_label*/";
    if (!CurrentFunc) return "/*no_func*/";
    if (const auto* Lop = std::get_if<LabelOp>(&Instr.Operands[Index])) {
        const auto* B = CurrentFunc->BlockById(Lop->BlockId);
        if (B && B->GuestStart) {
            char Buf[24];
            std::snprintf(Buf, sizeof(Buf), "L_%08X", B->GuestStart);
            return Buf;
        }
        return "blk_id" + std::to_string(Lop->BlockId);
    }
    if (const auto* Iop = std::get_if<ImmOp>(&Instr.Operands[Index])) {
        const uint32_t Addr = static_cast<uint32_t>(Iop->Value);
        if (CurrentFunc->AddrToBlock.find(Addr) != CurrentFunc->AddrToBlock.end()) {
            char Buf[24];
            std::snprintf(Buf, sizeof(Buf), "L_%08X", Addr);
            return Buf;
        }
        char Buf[40];
        std::snprintf(Buf, sizeof(Buf), "_UNRESOLVED_0x%08X_", Addr);
        return Buf;
    }
    return "/*bad_label*/";
}

bool CppEmitter::EmitControlFlowInstr(const IrInstr& Instr, std::ostream& Out, const std::string& Pad,
                                      const std::string& Apc) {
    auto Op = [&](size_t I) -> std::string {
        return I < Instr.Operands.size() ? FormatOperand(Instr.Operands[I]) : "/*missing*/";
    };
    auto ImmVal = [&](size_t I) -> uint64_t {
        if (I >= Instr.Operands.size()) return 0;
        if (const auto* V = std::get_if<ImmOp>(&Instr.Operands[I])) return V->Value;
        return 0;
    };

#define EMIT(...) Out << Pad << Apc << __VA_ARGS__ << "\n"
    const std::string DispatchFn = Config.EmitC ? "SplatDispatchMem" : "DispatchMem";
    const std::string CallIndirectFn = Config.EmitC ? "SplatCallIndirectMem" : "CallIndirectMem";

    auto EmitCondBranchTargets = [&](const std::string& Cond, const std::string& TTgt, const std::string& FTgt,
                                     bool AllowDirectTail) {
        const bool TUnres = Detail::IsUnresolved(TTgt);
        const bool FUnres = Detail::IsUnresolved(FTgt);
        if (!TUnres && !FUnres) {
            EMIT("if (" << Cond << ") goto " << TTgt << "; else goto " << FTgt << ";");
        } else if (TUnres && !FUnres) {
            const uint32_t Addr = Detail::UnresolvedAddr(TTgt);
            if (Addr == 0) {
                EMIT("if (!(" << Cond << ")) goto " << FTgt << "; // addr-0 trap skipped");
            } else if (AllowDirectTail && Ir.FunctionAt(Addr)) {
                EMIT("if (" << Cond << ") { " << DirectCall(Addr) << "; return; }");
                EMIT("goto " << FTgt << ";");
            } else {
                EMIT("if (" << Cond << ") { " << DispatchFn << "(Cpu, Mem, 0x" << std::hex << std::setw(8)
                            << std::setfill('0') << Addr << "u); return; }");
                EMIT("goto " << FTgt << ";");
            }
        } else if (!TUnres && FUnres) {
            const uint32_t Addr = Detail::UnresolvedAddr(FTgt);
            if (Addr == 0) {
                EMIT("if (" << Cond << ") goto " << TTgt << "; // else: addr-0 trap, fall-through");
            } else if (AllowDirectTail && Ir.FunctionAt(Addr)) {
                EMIT("if (" << Cond << ") goto " << TTgt << ";");
                EMIT(DirectCall(Addr) << "; return;");
            } else {
                EMIT("if (" << Cond << ") goto " << TTgt << ";");
                EMIT(DispatchFn << "(Cpu, Mem, 0x" << std::hex << std::setw(8) << std::setfill('0') << Addr
                                << "u); return;");
            }
        } else {
            const uint32_t TAddr = Detail::UnresolvedAddr(TTgt);
            const uint32_t FAddr = Detail::UnresolvedAddr(FTgt);
            if (TAddr == 0 && FAddr == 0) {
                Out << Pad << "// both-trap branch at " << Apc << " skipped\n";
            } else if (TAddr == 0) {
                EMIT("if (!(" << Cond << ")) { " << DispatchFn << "(Cpu, Mem, 0x" << std::hex << std::setw(8)
                              << std::setfill('0') << FAddr << "u); return; }");
            } else if (FAddr == 0) {
                EMIT("if (" << Cond << ") { " << DispatchFn << "(Cpu, Mem, 0x" << std::hex << std::setw(8)
                            << std::setfill('0') << TAddr << "u); return; }");
            } else {
                EMIT(DispatchFn << "(Cpu, Mem, (" << Cond << ") ? 0x" << std::hex << std::setw(8) << std::setfill('0')
                                << TAddr << "u : 0x" << std::setw(8) << std::setfill('0') << FAddr << "u); return;");
            }
        }
    };

    switch (Instr.Op) {
    case Opcode::Jump: {
        const std::string Tgt = ResolveTarget(Instr, 0);
        if (!Detail::IsUnresolved(Tgt)) {
            EMIT("goto " << Tgt << ";");
        } else {
            const uint32_t Addr = Detail::UnresolvedAddr(Tgt);
            if (Addr == 0)
                EMIT("return; // unconditional addr-0 trap");
            else if (Ir.FunctionAt(Addr))
                EMIT(DirectCall(Addr) << "; return;");
            else
                EMIT(DispatchFn << "(Cpu, Mem, 0x" << std::hex << std::setw(8) << std::setfill('0') << Addr
                                << "u); return;");
        }
        return true;
    }
    case Opcode::Branch:
        EmitCondBranchTargets(Op(0), ResolveTarget(Instr, 1), ResolveTarget(Instr, 2), false);
        return true;
    case Opcode::BranchCmp:
        EmitCondBranchTargets(Detail::FusedCmpCondition(Op(0), Op(1), static_cast<uint32_t>(ImmVal(4))),
                              ResolveTarget(Instr, 2), ResolveTarget(Instr, 3), true);
        return true;
    case Opcode::IndirectJump: {
        if (CurrentFunc) {
            if (auto Targets = CurrentFunc->IndirectJumpTargets.find(Instr.GuestAddr);
                Targets != CurrentFunc->IndirectJumpTargets.end()) {
                EMIT("switch (Cpu->ctr & ~3u) {");
                for (uint32_t T : Targets->second) {
                    EMIT("case 0x" << std::hex << T << "u: goto " << Names.BlockLabel(CurrentFunc->EntryAddr, T)
                                   << ";");
                }
                EMIT("default: " << DispatchFn << "(Cpu, Mem, Cpu->ctr & ~3u); return;");
                EMIT("}");
                return true;
            }
        }
        EMIT(DispatchFn << "(Cpu, Mem, Cpu->ctr); return;");
        return true;
    }
    case Opcode::Return: EMIT("return;"); return true;
    case Opcode::ConditionalReturn:
    case Opcode::ConditionalReturnCmp: {
        const std::string Cond = Instr.Op == Opcode::ConditionalReturnCmp
                                     ? Detail::FusedCmpCondition(Op(0), Op(1), static_cast<uint32_t>(ImmVal(3)))
                                     : Op(0);
        const std::string FTgt = ResolveTarget(Instr, Instr.Op == Opcode::ConditionalReturnCmp ? 2 : 1);
        EMIT("if (" << Cond << ") return;");
        if (!Detail::IsUnresolved(FTgt))
            EMIT("goto " << FTgt << ";");
        else
            EMIT(DispatchFn << "(Cpu, Mem, 0x" << std::hex << std::setw(8) << std::setfill('0')
                            << Detail::UnresolvedAddr(FTgt) << "u); return;");
        return true;
    }
    case Opcode::ConditionalCall:
    case Opcode::ConditionalCallCmp: {
        const std::string Cond = Instr.Op == Opcode::ConditionalCallCmp
                                     ? Detail::FusedCmpCondition(Op(0), Op(1), static_cast<uint32_t>(ImmVal(3)))
                                     : Op(0);
        const uint32_t Target = static_cast<uint32_t>(ImmVal(Instr.Op == Opcode::ConditionalCallCmp ? 2 : 1));
        EMIT("Cpu->lr = 0x" << std::hex << (Instr.GuestAddr + 4u) << "u;");
        if (Target == Instr.GuestAddr + 4u) return true;
        if (!Ir.FunctionAt(Target)) {
            EMIT("if (" << Cond << ") " << DispatchFn << "(Cpu, Mem, 0x" << std::hex << std::setw(8)
                        << std::setfill('0') << Target << "u);");
        } else {
            EMIT("if (" << Cond << ") " << DirectCall(Target) << ";");
        }
        return true;
    }
    case Opcode::Call: {
        const uint32_t Target = static_cast<uint32_t>(ImmVal(0));
        EMIT("Cpu->lr = 0x" << std::hex << (Instr.GuestAddr + 4u) << "u;");
        if (!Ir.FunctionAt(Target)) {
            EMIT(DispatchFn << "(Cpu, Mem, 0x" << std::hex << std::setw(8) << std::setfill('0') << Target << "u);");
            return true;
        }
        EMIT(DirectCall(Target) << ";");
        return true;
    }
    case Opcode::IndirectCall:
        EMIT("Cpu->lr = 0x" << std::hex << (Instr.GuestAddr + 4u) << "u;");
        EMIT(CallIndirectFn << "(Cpu, Mem, Cpu->ctr);");
        return true;
    default: return false;
    }

#undef EMIT
}

} // namespace SplatPortEngine::Recompiler::Codegen
