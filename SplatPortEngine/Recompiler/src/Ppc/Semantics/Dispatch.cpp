#include "Ppc/Semantics.hpp"

namespace SplatPortEngine::Recompiler::Ppc {
namespace Detail {

using namespace Ir;

static bool LowerCore(const Instruction& Insn, IrBuilder& Builder, IrFunction& Func) {
    if (Insn.Class == InstrClass::Paired) {
        if (Insn.MnemonicKind == Mnemonic::Unknown) return false;
        Builder.EmitVoid(Opcode::PairedSingle, {Imm(Insn.Word)}, Insn.Addr);
        return true;
    }
    if (Insn.MnemonicKind == Mnemonic::Tw || Insn.MnemonicKind == Mnemonic::Twi) {
        Builder.EmitVoid(Opcode::Trap, {Imm(Insn.Word), Imm(Insn.Addr)}, Insn.Addr);
        return true;
    }
    if (Insn.MnemonicKind == Mnemonic::MtSpr || Insn.MnemonicKind == Mnemonic::MfSpr) {
        const uint32_t SprNum = ((Insn.Word >> 16) & 31u) | (((Insn.Word >> 11) & 31u) << 5);
        if ((SprNum >= 912 && SprNum <= 919) || (SprNum >= 896 && SprNum <= 903)) {
            Builder.EmitVoid(Opcode::PairedSingle, {Imm(Insn.Word)}, Insn.Addr);
            return true;
        }
    }

    switch (Insn.MnemonicKind) {
    case Mnemonic::Cmp:
    case Mnemonic::CmpI:
    case Mnemonic::CmpL:
    case Mnemonic::CmpLI:
    case Mnemonic::FCmpU:
    case Mnemonic::FCmpO: return LowerCompare(Insn, Builder, Func);
    default: break;
    }

    switch (Insn.Class) {
    case InstrClass::Integer: return LowerInteger(Insn, Builder, Func);
    case InstrClass::Rotate: return LowerRotate(Insn, Builder, Func);
    case InstrClass::Float: return LowerFloat(Insn, Builder, Func);
    case InstrClass::Load: return LowerLoad(Insn, Builder, Func);
    case InstrClass::Store: return LowerStore(Insn, Builder, Func);
    case InstrClass::LoadMultiple:
    case InstrClass::StoreMultiple: {
        if ((Insn.Word >> 26) != 46 && (Insn.Word >> 26) != 47) return false;
        // Snapshot EA before loading any register that could alias rA.
        const VReg Base = Builder.CreateAdd(Insn.Ra ? Reg(VReg::Gpr(Insn.Ra)) : Imm(0u),
                                            Imm(static_cast<uint32_t>(Insn.Imm)), Insn.Addr);
        for (uint32_t R = Insn.Rd; R < 32; ++R) {
            const VReg Ea = Builder.CreateAdd(Reg(Base), Imm((R - Insn.Rd) * 4u), Insn.Addr);
            if (Insn.Class == InstrClass::LoadMultiple)
                Builder.Emit(Opcode::Load32, VReg::Gpr(R), {Reg(Ea)}, Insn.Addr);
            else
                Builder.CreateStore32(Reg(VReg::Gpr(R)), Reg(Ea), Insn.Addr);
        }
        return true;
    }
    case InstrClass::Branch: return LowerBranch(Insn, Builder, Func);
    case InstrClass::CacheControl:
        if (Insn.MnemonicKind == Mnemonic::Dcbz) {
            const VReg Ea =
                Builder.CreateAdd(Insn.Ra ? Reg(VReg::Gpr(Insn.Ra)) : Imm(0u), Reg(VReg::Gpr(Insn.Rb)), Insn.Addr);
            const VReg Line = Func.AllocTemp();
            Builder.Emit(Opcode::And, Line, {Reg(Ea), Imm(~31u)}, Insn.Addr);
            Builder.EmitVoid(Opcode::Zero32Bytes, {Reg(Line)}, Insn.Addr);
            return true;
        }
        Builder.CreateNop(Insn.Addr);
        return true;
    default: Builder.CreateNop(Insn.Addr); return true;
    }
}

} // namespace Detail

bool LowerToIr(const Instruction& Insn, Ir::IrBuilder& Builder, Ir::IrFunction& Func) {
    if (!Detail::LowerCore(Insn, Builder, Func)) return false;

    // Single-precision ops round to float and mirror ps0 into ps1 on Espresso.
    switch (Insn.MnemonicKind) {
    case Mnemonic::FAddS:
    case Mnemonic::FSubS:
    case Mnemonic::FMulS:
    case Mnemonic::FDivS:
    case Mnemonic::FMAddS:
    case Mnemonic::FMSubS:
    case Mnemonic::FNMAddS:
    case Mnemonic::FNMSubS:
    case Mnemonic::FRes:
    case Mnemonic::FSqrtS:
        Builder.Emit(Ir::Opcode::FRound, Ir::VReg::Fpr(Insn.Rd), {Ir::Reg(Ir::VReg::Fpr(Insn.Rd))}, Insn.Addr);
        [[fallthrough]];
    case Mnemonic::Lfs:
    case Mnemonic::LfsX:
    case Mnemonic::LfsU:
    case Mnemonic::LfsUX:
    case Mnemonic::FRsp: Builder.EmitVoid(Ir::Opcode::PairedFill, {Ir::Imm(Insn.Rd)}, Insn.Addr); break;
    default: break;
    }
    return true;
}

} // namespace SplatPortEngine::Recompiler::Ppc
