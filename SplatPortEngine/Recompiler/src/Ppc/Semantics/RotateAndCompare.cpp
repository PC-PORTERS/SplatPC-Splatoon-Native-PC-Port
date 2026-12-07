#include "Ppc/SemanticsDetail.hpp"

namespace SplatPortEngine::Recompiler::Ppc {
namespace Detail {

static uint32_t PpcMask(uint32_t Mb, uint32_t Me) {
    uint32_t Mask = 0;
    if (Mb <= Me) {
        for (uint32_t I = Mb; I <= Me; ++I) Mask |= (1u << (31 - I));
    } else {
        for (uint32_t I = 0; I <= Me; ++I) Mask |= (1u << (31 - I));
        for (uint32_t I = Mb; I <= 31; ++I) Mask |= (1u << (31 - I));
    }
    return Mask;
}

} // namespace Detail

using namespace Ir;

bool LowerCompare(const Instruction& Insn, IrBuilder& B, IrFunction&) {
    const uint32_t Ga = Insn.Addr;
    const uint32_t Crf = Insn.Rd >> 2;
    switch (Insn.MnemonicKind) {
    case Mnemonic::Cmp:
        B.Emit(Opcode::CmpSigned, VReg::Cr(Crf), {Reg(VReg::Gpr(Insn.Ra)), Reg(VReg::Gpr(Insn.Rb))}, Ga);
        Detail::EmitCrSo(VReg::Cr(Crf), B, Ga);
        return true;
    case Mnemonic::CmpI:
        B.Emit(Opcode::CmpSigned, VReg::Cr(Crf), {Reg(VReg::Gpr(Insn.Ra)), Imm(static_cast<uint32_t>(Insn.Imm))}, Ga);
        Detail::EmitCrSo(VReg::Cr(Crf), B, Ga);
        return true;
    case Mnemonic::CmpL:
        B.Emit(Opcode::CmpUnsigned, VReg::Cr(Crf), {Reg(VReg::Gpr(Insn.Ra)), Reg(VReg::Gpr(Insn.Rb))}, Ga);
        Detail::EmitCrSo(VReg::Cr(Crf), B, Ga);
        return true;
    case Mnemonic::CmpLI:
        B.Emit(Opcode::CmpUnsigned, VReg::Cr(Crf), {Reg(VReg::Gpr(Insn.Ra)), Imm(Insn.Uimm)}, Ga);
        Detail::EmitCrSo(VReg::Cr(Crf), B, Ga);
        return true;
    case Mnemonic::FCmpU:
    case Mnemonic::FCmpO:
        B.Emit(Opcode::CmpFloat, VReg::Cr(Crf), {Reg(VReg::Fpr(Insn.Ra)), Reg(VReg::Fpr(Insn.Rb))}, Ga);
        return true;
    default: B.CreateNop(Ga); return true;
    }
}

bool LowerSpr(const Instruction& Insn, IrBuilder& B, IrFunction& F) {
    return LowerInteger(Insn, B, F);
}

bool LowerRotate(const Instruction& Insn, IrBuilder& B, IrFunction& F) {
    const uint32_t Ga = Insn.Addr;
    auto Temp = [&](Opcode Op, std::vector<IrOperand> Args) {
        const VReg Value = F.AllocTemp();
        B.Emit(Op, Value, std::move(Args), Ga);
        return Value;
    };

    switch (Insn.MnemonicKind) {
    case Mnemonic::Rlwinm:
        B.Emit(Opcode::ExtractBits, VReg::Gpr(Insn.Ra),
               {Reg(VReg::Gpr(Insn.Rd)), Imm(Insn.Sh), Imm(Insn.Mb), Imm(Insn.Me)}, Ga);
        if (Insn.Rc) Detail::EmitRc(VReg::Gpr(Insn.Ra), B, Ga);
        return true;

    case Mnemonic::Rlwimi: {
        const uint32_t Mask = Detail::PpcMask(Insn.Mb, Insn.Me);
        const VReg Ins = F.AllocTemp();
        B.Emit(Opcode::ExtractBits, Ins, {Reg(VReg::Gpr(Insn.Rd)), Imm(Insn.Sh), Imm(Insn.Mb), Imm(Insn.Me)}, Ga);
        const VReg Kept = F.AllocTemp();
        B.Emit(Opcode::And, Kept, {Reg(VReg::Gpr(Insn.Ra)), Imm(~Mask)}, Ga);
        B.Emit(Opcode::Or, VReg::Gpr(Insn.Ra), {Reg(Kept), Reg(Ins)}, Ga);
        if (Insn.Rc) Detail::EmitRc(VReg::Gpr(Insn.Ra), B, Ga);
        return true;
    }

    case Mnemonic::Rlwnm:
        B.Emit(Opcode::ExtractBits, VReg::Gpr(Insn.Ra),
               {Reg(VReg::Gpr(Insn.Rd)), Reg(VReg::Gpr(Insn.Rb)), Imm(Insn.Mb), Imm(Insn.Me)}, Ga);
        if (Insn.Rc) Detail::EmitRc(VReg::Gpr(Insn.Ra), B, Ga);
        return true;

    case Mnemonic::Slw:
    case Mnemonic::Srw: {
        const bool Left = Insn.MnemonicKind == Mnemonic::Slw;
        const VReg Amount = Temp(Opcode::And, {Reg(VReg::Gpr(Insn.Rb)), Imm(63)});
        const VReg Shifted = Temp(Left ? Opcode::Shl : Opcode::Shr, {Reg(VReg::Gpr(Insn.Rd)), Reg(Amount)});
        const VReg Keep = Temp(
            Opcode::Sub, {Reg(Temp(Opcode::And, {Reg(Temp(Opcode::Shr, {Reg(Amount), Imm(5)})), Imm(1)})), Imm(1)});
        B.Emit(Opcode::And, VReg::Gpr(Insn.Ra), {Reg(Shifted), Reg(Keep)}, Ga);
        if (Insn.Rc) Detail::EmitRc(VReg::Gpr(Insn.Ra), B, Ga);
        return true;
    }

    case Mnemonic::Sraw:
    case Mnemonic::SrawI: {
        const bool Immediate = Insn.MnemonicKind == Mnemonic::SrawI;
        // Snapshot RS and amount first in case RA aliases one of them.
        const VReg Source = Temp(Opcode::Move, {Reg(VReg::Gpr(Insn.Rd))});
        const VReg Amount =
            Immediate ? Temp(Opcode::Move, {Imm(Insn.Sh & 31u)}) : Temp(Opcode::Move, {Reg(VReg::Gpr(Insn.Rb))});
        const VReg Result = Temp(Opcode::SarResult, {Reg(Source), Reg(Amount)});
        const VReg Carry = Temp(Opcode::SarCarryOut, {Reg(Source), Reg(Amount)});
        const VReg Xer = Temp(Opcode::And, {Reg(VReg::Xer()), Imm(~0x20000000u)});
        B.Emit(Opcode::Move, VReg::Xer(),
               {Reg(Temp(Opcode::Or, {Reg(Xer), Reg(Temp(Opcode::Shl, {Reg(Carry), Imm(29)}))}))}, Ga);
        B.Emit(Opcode::Move, VReg::Gpr(Insn.Ra), {Reg(Result)}, Ga);
        if (Insn.Rc) Detail::EmitRc(VReg::Gpr(Insn.Ra), B, Ga);
        return true;
    }

    default: B.CreateNop(Ga); return true;
    }
}

} // namespace SplatPortEngine::Recompiler::Ppc
