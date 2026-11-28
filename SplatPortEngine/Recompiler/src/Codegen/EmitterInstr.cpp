#include "Codegen/CppEmitter.hpp"
#include <cstdio>

namespace SplatPortEngine::Recompiler::Codegen {

using namespace Ir;

void CppEmitter::EmitInstr(const IrInstr& Instr, std::ostream& Out, int Indent) {
    const std::string Pad(static_cast<size_t>(Indent) * 4, ' ');
    char AddrBuf[20] = {};
    if (Config.EmitComments && Instr.GuestAddr) std::snprintf(AddrBuf, sizeof(AddrBuf), "/* %08X */ ", Instr.GuestAddr);
    const std::string Apc(AddrBuf);
    const std::string Dst = Instr.Result ? FormatVReg(*Instr.Result) : std::string{};

    auto Op = [&](size_t I) -> std::string {
        return I < Instr.Operands.size() ? FormatOperand(Instr.Operands[I]) : "/*missing*/";
    };
    auto ImmVal = [&](size_t I) -> uint64_t {
        if (I >= Instr.Operands.size()) return 0;
        if (const auto* V = std::get_if<ImmOp>(&Instr.Operands[I])) return V->Value;
        return 0;
    };

#define EMIT(...) Out << Pad << Apc << __VA_ARGS__ << "\n"

    switch (Instr.Op) {
    case Opcode::Nop:
        if (Config.EmitComments) Out << Pad << Apc << "/* nop */\n";
        return;
    case Opcode::Undefined: EMIT("__builtin_unreachable();"); return;
    case Opcode::Phi: Out << Pad << "// phi\n"; return;

    case Opcode::Move: EMIT(Dst << " = " << Op(0) << ";"); return;
    case Opcode::ZeroExtend: {
        const uint32_t Mask = (ImmVal(1) >= 32) ? 0xFFFFFFFFu : static_cast<uint32_t>((1u << ImmVal(1)) - 1u);
        char Mb[16];
        std::snprintf(Mb, sizeof(Mb), "0x%08Xu", Mask);
        EMIT(Dst << " = " << Op(0) << " & " << Mb << ";");
        return;
    }
    case Opcode::SignExtend:
        EMIT(Dst << " = (uint32_t)(int32_t)((int" << std::dec << ImmVal(1) << "_t)" << Op(0) << ");");
        return;

    case Opcode::Add: EMIT(Dst << " = " << Op(0) << " + " << Op(1) << ";"); return;
    case Opcode::Sub: EMIT(Dst << " = " << Op(0) << " - " << Op(1) << ";"); return;
    case Opcode::AddCarryIn: EMIT(Dst << " = AddCi32(" << Op(0) << ", " << Op(1) << ", " << Op(2) << ");"); return;
    case Opcode::CarryFromAdd: EMIT(Dst << " = CarryOut32(" << Op(0) << ", " << Op(1) << ", " << Op(2) << ");"); return;
    case Opcode::SarResult: EMIT(Dst << " = SrawResult(" << Op(0) << ", " << Op(1) << ");"); return;
    case Opcode::SarCarryOut: EMIT(Dst << " = SrawCarry(" << Op(0) << ", " << Op(1) << ");"); return;
    case Opcode::Mul: EMIT(Dst << " = (uint32_t)((int32_t)" << Op(0) << " * (int32_t)" << Op(1) << ");"); return;
    case Opcode::MulHigh:
        EMIT(Dst << " = (uint32_t)(((int64_t)(int32_t)" << Op(0) << " * (int64_t)(int32_t)" << Op(1) << ") >> 32);");
        return;
    case Opcode::MulHighU:
        EMIT(Dst << " = (uint32_t)(((uint64_t)" << Op(0) << " * (uint64_t)" << Op(1) << ") >> 32);");
        return;
    case Opcode::Div: EMIT(Dst << " = DivW(" << Op(0) << ", " << Op(1) << ");"); return;
    case Opcode::DivU: EMIT(Dst << " = DivWu(" << Op(0) << ", " << Op(1) << ");"); return;
    case Opcode::Neg: EMIT(Dst << " = (uint32_t)(-(int32_t)" << Op(0) << ");"); return;
    case Opcode::Abs: EMIT(Dst << " = Abs32(" << Op(0) << ");"); return;

    case Opcode::And: EMIT(Dst << " = " << Op(0) << " & " << Op(1) << ";"); return;
    case Opcode::Or: EMIT(Dst << " = " << Op(0) << " | " << Op(1) << ";"); return;
    case Opcode::Xor: EMIT(Dst << " = " << Op(0) << " ^ " << Op(1) << ";"); return;
    case Opcode::Not: EMIT(Dst << " = ~" << Op(0) << ";"); return;
    case Opcode::Shl: EMIT(Dst << " = " << Op(0) << " << (" << Op(1) << " & 31u);"); return;
    case Opcode::Shr: EMIT(Dst << " = " << Op(0) << " >> (" << Op(1) << " & 31u);"); return;
    case Opcode::Sar: EMIT(Dst << " = (uint32_t)((int32_t)" << Op(0) << " >> (" << Op(1) << " & 31u));"); return;
    case Opcode::RotLeft: EMIT(Dst << " = Rotl32(" << Op(0) << ", " << Op(1) << ");"); return;
    case Opcode::RotRight: EMIT(Dst << " = Rotr32(" << Op(0) << ", " << Op(1) << ");"); return;
    case Opcode::CountLeadingZeros: EMIT(Dst << " = Clz32(" << Op(0) << ");"); return;
    case Opcode::CountLeadingOnes: EMIT(Dst << " = Clo32(" << Op(0) << ");"); return;
    case Opcode::PopCount: EMIT(Dst << " = PopCount32(" << Op(0) << ");"); return;
    case Opcode::ExtractBits:
        EMIT(Dst << " = Rlwinm(" << Op(0) << ", " << Op(1) << ", " << Op(2) << ", " << Op(3) << ");");
        return;

    case Opcode::CmpSigned: EMIT(Dst << " = CmpS32(" << Op(0) << ", " << Op(1) << ");"); return;
    case Opcode::CmpUnsigned: EMIT(Dst << " = CmpU32(" << Op(0) << ", " << Op(1) << ");"); return;
    case Opcode::CmpFloat: EMIT(Dst << " = CmpF64(" << Op(0) << ", " << Op(1) << ");"); return;

    case Opcode::Load8: EMIT(Dst << " = Read8(Mem, " << Op(0) << ");"); return;
    case Opcode::Load8S: EMIT(Dst << " = (uint32_t)(int32_t)(int8_t)Read8(Mem, " << Op(0) << ");"); return;
    case Opcode::Load16: EMIT(Dst << " = Read16(Mem, " << Op(0) << ");"); return;
    case Opcode::Load16S: EMIT(Dst << " = (uint32_t)(int32_t)(int16_t)Read16(Mem, " << Op(0) << ");"); return;
    case Opcode::Load32: EMIT(Dst << " = Read32(Mem, " << Op(0) << ");"); return;
    case Opcode::LoadReserve32: EMIT(Dst << " = LwarxMem(Cpu, Mem, " << Op(0) << ");"); return;
    case Opcode::Load64: EMIT(Dst << " = Read64(Mem, " << Op(0) << ");"); return;
    case Opcode::LoadFloat32: EMIT(Dst << " = ReadF32(Mem, " << Op(0) << ");"); return;
    case Opcode::LoadFloat64: EMIT(Dst << " = ReadF64(Mem, " << Op(0) << ");"); return;
    case Opcode::Load16Reversed: EMIT(Dst << " = Read16Rev(Mem, " << Op(0) << ");"); return;
    case Opcode::Load32Reversed: EMIT(Dst << " = Read32Rev(Mem, " << Op(0) << ");"); return;
    case Opcode::Store8: EMIT("Write8(Mem, " << Op(1) << ", (uint8_t)" << Op(0) << ");"); return;
    case Opcode::Store16: EMIT("Write16(Mem, " << Op(1) << ", (uint16_t)" << Op(0) << ");"); return;
    case Opcode::Store32: EMIT("Write32(Mem, " << Op(1) << ", " << Op(0) << ");"); return;
    case Opcode::StoreConditional32: EMIT("StwcxMem(Cpu, Mem, " << Op(1) << ", " << Op(0) << ");"); return;
    case Opcode::Store64: EMIT("Write64(Mem, " << Op(1) << ", " << Op(0) << ");"); return;
    case Opcode::StoreFloat32: EMIT("WriteF32(Mem, " << Op(1) << ", " << Op(0) << ");"); return;
    case Opcode::StoreFloat64: EMIT("WriteF64(Mem, " << Op(1) << ", " << Op(0) << ");"); return;
    case Opcode::Store16Reversed: EMIT("Write16Rev(Mem, " << Op(1) << ", (uint16_t)" << Op(0) << ");"); return;
    case Opcode::Store32Reversed: EMIT("Write32Rev(Mem, " << Op(1) << ", " << Op(0) << ");"); return;
    case Opcode::Zero32Bytes: EMIT("Zero32(Mem, " << Op(0) << ");"); return;
    case Opcode::StoreFloatInteger32: EMIT("Write32(Mem, " << Op(1) << ", FprLowWord(" << Op(0) << "));"); return;
    case Opcode::PairedSingle: {
        char Word[16];
        std::snprintf(Word, sizeof(Word), "0x%08Xu", static_cast<uint32_t>(ImmVal(0)));
        EMIT("PsConstant<" << Word << ">(Cpu, Mem);");
        return;
    }
    case Opcode::Trap: {
        char Text[48];
        std::snprintf(Text, sizeof(Text), "0x%08Xu, 0x%08Xu", static_cast<uint32_t>(ImmVal(0)),
                      static_cast<uint32_t>(ImmVal(1)));
        EMIT("Trap(Cpu, " << Text << ");");
        return;
    }
    case Opcode::PairedFill: {
        const auto N = ImmVal(0);
        EMIT("Cpu->ps1[" << std::to_string(N) << "] = Cpu->f[" << std::to_string(N) << "];");
        return;
    }

    case Opcode::FSelect: EMIT(Dst << " = (" << Op(0) << " >= 0.0) ? " << Op(1) << " : " << Op(2) << ";"); return;
    case Opcode::FAdd: EMIT(Dst << " = " << Op(0) << " + " << Op(1) << ";"); return;
    case Opcode::FSub: EMIT(Dst << " = " << Op(0) << " - " << Op(1) << ";"); return;
    case Opcode::FMul: EMIT(Dst << " = " << Op(0) << " * " << Op(1) << ";"); return;
    case Opcode::FDiv: EMIT(Dst << " = " << Op(0) << " / " << Op(1) << ";"); return;
    case Opcode::FNeg: EMIT(Dst << " = -" << Op(0) << ";"); return;
    case Opcode::FAbs: EMIT(Dst << " = std::fabs(" << Op(0) << ");"); return;
    case Opcode::FSqrt: EMIT(Dst << " = std::sqrt(" << Op(0) << ");"); return;
    case Opcode::FRound: EMIT(Dst << " = FRound(" << Op(0) << ");"); return;
    case Opcode::FMadd: EMIT(Dst << " = std::fma(" << Op(0) << ", " << Op(1) << ", " << Op(2) << ");"); return;
    case Opcode::FMsub: EMIT(Dst << " = std::fma(" << Op(0) << ", " << Op(1) << ", -(" << Op(2) << "));"); return;
    case Opcode::FNmadd: EMIT(Dst << " = -std::fma(" << Op(0) << ", " << Op(1) << ", " << Op(2) << ");"); return;
    case Opcode::FNmsub: EMIT(Dst << " = -std::fma(" << Op(0) << ", " << Op(1) << ", -(" << Op(2) << "));"); return;
    case Opcode::FCvtToInt: EMIT(Dst << " = (uint32_t)(int32_t)" << Op(0) << ";"); return;
    case Opcode::FCvtToIntZero: EMIT("Fctiwz(Cpu, " << Dst << ", " << Op(0) << ", " << Op(1) << " != 0);"); return;
    case Opcode::FCvtFromInt: EMIT(Dst << " = (double)(int32_t)" << Op(0) << ";"); return;
    case Opcode::FCvtPrecision: EMIT(Dst << " = (double)(float)" << Op(0) << ";"); return;

    default:
        if (!EmitControlFlowInstr(Instr, Out, Pad, Apc))
            Out << Pad << "// unhandled opcode " << std::dec << static_cast<int>(Instr.Op) << "\n";
        return;
    }

#undef EMIT
}

std::string CppEmitter::FormatOperand(const IrOperand& Op) const {
    if (const auto* ImmVal = std::get_if<ImmOp>(&Op)) {
        char Buf[24];
        std::snprintf(Buf, sizeof(Buf), "0x%08Xu", static_cast<uint32_t>(ImmVal->Value));
        return Buf;
    }
    if (const auto* R = std::get_if<RegOp>(&Op)) return FormatVReg(R->Reg);
    if (const auto* L = std::get_if<LabelOp>(&Op)) {
        if (CurrentFunc) {
            const auto* B = CurrentFunc->BlockById(L->BlockId);
            if (B && B->GuestStart) {
                char Buf[24];
                std::snprintf(Buf, sizeof(Buf), "L_%08X", B->GuestStart);
                return Buf;
            }
        }
        return "blk_id" + std::to_string(L->BlockId);
    }
    return "/*unknown_operand*/";
}

std::string CppEmitter::FormatVReg(const VReg& Vr) const {
    switch (Vr.Kind) {
    case RegKind::Gpr: return "Cpu->r[" + std::to_string(Vr.Index) + "]";
    case RegKind::Fpr: return "Cpu->f[" + std::to_string(Vr.Index) + "]";
    case RegKind::Cr: return "Cpu->cr[" + std::to_string(Vr.Index) + "]";
    case RegKind::Lr: return "Cpu->lr";
    case RegKind::Ctr: return "Cpu->ctr";
    case RegKind::Xer: return "Cpu->xer";
    case RegKind::Temp:
        if (FpTemps.count(Vr.Index)) return "_ft" + std::to_string(Vr.Index);
        return "_t" + std::to_string(Vr.Index);
    }
    return "/*unknown_reg*/";
}

} // namespace SplatPortEngine::Recompiler::Codegen
