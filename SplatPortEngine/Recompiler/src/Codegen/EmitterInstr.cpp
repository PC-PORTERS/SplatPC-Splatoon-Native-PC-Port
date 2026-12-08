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
    const char* Rt = Config.EmitC ? "Splat" : "";
    const char* MathNs = Config.EmitC ? "" : "std::";

    switch (Instr.Op) {
    case Opcode::Nop:
        if (Config.EmitComments) Out << Pad << Apc << "/* nop */\n";
        return;
    case Opcode::Undefined: EMIT("SPLAT_UNREACHABLE();"); return;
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
    case Opcode::AddCarryIn:
        EMIT(Dst << " = " << Rt << "AddCi32(" << Op(0) << ", " << Op(1) << ", " << Op(2) << ");");
        return;
    case Opcode::CarryFromAdd:
        EMIT(Dst << " = " << Rt << "CarryOut32(" << Op(0) << ", " << Op(1) << ", " << Op(2) << ");");
        return;
    case Opcode::SarResult: EMIT(Dst << " = " << Rt << "SrawResult(" << Op(0) << ", " << Op(1) << ");"); return;
    case Opcode::SarCarryOut: EMIT(Dst << " = " << Rt << "SrawCarry(" << Op(0) << ", " << Op(1) << ");"); return;
    case Opcode::Mul: EMIT(Dst << " = (uint32_t)((int32_t)" << Op(0) << " * (int32_t)" << Op(1) << ");"); return;
    case Opcode::MulHigh:
        EMIT(Dst << " = (uint32_t)(((int64_t)(int32_t)" << Op(0) << " * (int64_t)(int32_t)" << Op(1) << ") >> 32);");
        return;
    case Opcode::MulHighU:
        EMIT(Dst << " = (uint32_t)(((uint64_t)" << Op(0) << " * (uint64_t)" << Op(1) << ") >> 32);");
        return;
    case Opcode::Div: EMIT(Dst << " = " << Rt << "DivW(" << Op(0) << ", " << Op(1) << ");"); return;
    case Opcode::DivU: EMIT(Dst << " = " << Rt << "DivWu(" << Op(0) << ", " << Op(1) << ");"); return;
    case Opcode::Neg: EMIT(Dst << " = (uint32_t)(-(int32_t)" << Op(0) << ");"); return;
    case Opcode::Abs: EMIT(Dst << " = " << Rt << "Abs32(" << Op(0) << ");"); return;

    case Opcode::And: EMIT(Dst << " = " << Op(0) << " & " << Op(1) << ";"); return;
    case Opcode::Or: EMIT(Dst << " = " << Op(0) << " | " << Op(1) << ";"); return;
    case Opcode::Xor: EMIT(Dst << " = " << Op(0) << " ^ " << Op(1) << ";"); return;
    case Opcode::Not: EMIT(Dst << " = ~" << Op(0) << ";"); return;
    case Opcode::Shl: EMIT(Dst << " = " << Op(0) << " << (" << Op(1) << " & 31u);"); return;
    case Opcode::Shr: EMIT(Dst << " = " << Op(0) << " >> (" << Op(1) << " & 31u);"); return;
    case Opcode::Sar: EMIT(Dst << " = (uint32_t)((int32_t)" << Op(0) << " >> (" << Op(1) << " & 31u));"); return;
    case Opcode::RotLeft: EMIT(Dst << " = " << Rt << "Rotl32(" << Op(0) << ", " << Op(1) << ");"); return;
    case Opcode::RotRight: EMIT(Dst << " = " << Rt << "Rotr32(" << Op(0) << ", " << Op(1) << ");"); return;
    case Opcode::CountLeadingZeros: EMIT(Dst << " = " << Rt << "Clz32(" << Op(0) << ");"); return;
    case Opcode::CountLeadingOnes: EMIT(Dst << " = " << Rt << "Clo32(" << Op(0) << ");"); return;
    case Opcode::PopCount: EMIT(Dst << " = " << Rt << "PopCount32(" << Op(0) << ");"); return;
    case Opcode::ExtractBits:
        EMIT(Dst << " = " << Rt << "Rlwinm(" << Op(0) << ", " << Op(1) << ", " << Op(2) << ", " << Op(3) << ");");
        return;

    case Opcode::CmpSigned: EMIT(Dst << " = " << Rt << "CmpS32(" << Op(0) << ", " << Op(1) << ");"); return;
    case Opcode::CmpUnsigned: EMIT(Dst << " = " << Rt << "CmpU32(" << Op(0) << ", " << Op(1) << ");"); return;
    case Opcode::CmpFloat: EMIT(Dst << " = " << Rt << "CmpF64(" << Op(0) << ", " << Op(1) << ");"); return;

    case Opcode::Load8: EMIT(Dst << " = " << Rt << "Read8(Mem, " << Op(0) << ");"); return;
    case Opcode::Load8S: EMIT(Dst << " = (uint32_t)(int32_t)(int8_t)" << Rt << "Read8(Mem, " << Op(0) << ");"); return;
    case Opcode::Load16: EMIT(Dst << " = " << Rt << "Read16(Mem, " << Op(0) << ");"); return;
    case Opcode::Load16S:
        EMIT(Dst << " = (uint32_t)(int32_t)(int16_t)" << Rt << "Read16(Mem, " << Op(0) << ");");
        return;
    case Opcode::Load32: EMIT(Dst << " = " << Rt << "Read32(Mem, " << Op(0) << ");"); return;
    case Opcode::LoadReserve32: EMIT(Dst << " = " << Rt << "LwarxMem(Cpu, Mem, " << Op(0) << ");"); return;
    case Opcode::Load64: EMIT(Dst << " = " << Rt << "Read64(Mem, " << Op(0) << ");"); return;
    case Opcode::LoadFloat32: EMIT(Dst << " = " << Rt << "ReadF32(Mem, " << Op(0) << ");"); return;
    case Opcode::LoadFloat64: EMIT(Dst << " = " << Rt << "ReadF64(Mem, " << Op(0) << ");"); return;
    case Opcode::Load16Reversed: EMIT(Dst << " = " << Rt << "Read16Rev(Mem, " << Op(0) << ");"); return;
    case Opcode::Load32Reversed: EMIT(Dst << " = " << Rt << "Read32Rev(Mem, " << Op(0) << ");"); return;
    case Opcode::Store8: EMIT(Rt << "Write8(Mem, " << Op(1) << ", (uint8_t)" << Op(0) << ");"); return;
    case Opcode::Store16: EMIT(Rt << "Write16(Mem, " << Op(1) << ", (uint16_t)" << Op(0) << ");"); return;
    case Opcode::Store32: EMIT(Rt << "Write32(Mem, " << Op(1) << ", " << Op(0) << ");"); return;
    case Opcode::StoreConditional32: EMIT(Rt << "StwcxMem(Cpu, Mem, " << Op(1) << ", " << Op(0) << ");"); return;
    case Opcode::Store64: EMIT(Rt << "Write64(Mem, " << Op(1) << ", " << Op(0) << ");"); return;
    case Opcode::StoreFloat32: EMIT(Rt << "WriteF32(Mem, " << Op(1) << ", " << Op(0) << ");"); return;
    case Opcode::StoreFloat64: EMIT(Rt << "WriteF64(Mem, " << Op(1) << ", " << Op(0) << ");"); return;
    case Opcode::Store16Reversed: EMIT(Rt << "Write16Rev(Mem, " << Op(1) << ", (uint16_t)" << Op(0) << ");"); return;
    case Opcode::Store32Reversed: EMIT(Rt << "Write32Rev(Mem, " << Op(1) << ", " << Op(0) << ");"); return;
    case Opcode::Zero32Bytes: EMIT(Rt << "Zero32(Mem, " << Op(0) << ");"); return;
    case Opcode::StoreFloatInteger32:
        EMIT(Rt << "Write32(Mem, " << Op(1) << ", " << Rt << "FprLowWord(" << Op(0) << "));");
        return;
    case Opcode::PairedSingle: {
        const uint32_t W = static_cast<uint32_t>(ImmVal(0));
        char Word[16];
        std::snprintf(Word, sizeof(Word), "0x%08Xu", W);
        if (!Config.EmitC) {
            EMIT("PsConstant<" << Word << ">(Cpu, Mem);");
            return;
        }
        const uint32_t OpCode = W >> 26;
        const uint32_t D = (W >> 21) & 31u;
        const uint32_t A = (W >> 16) & 31u;
        if (OpCode == 56u || OpCode == 57u || OpCode == 60u || OpCode == 61u) {
            const int Single = (W >> 15) & 1;
            const int Update = (OpCode == 57u || OpCode == 61u) ? 1 : 0;
            const uint32_t GqrIdx = (W >> 12) & 7u;
            const int32_t Disp = static_cast<int32_t>((W & 4095u) << 20) >> 20;
            const char* Fn = (OpCode < 60u) ? "SplatPsqLoad" : "SplatPsqStore";
            EMIT(Fn << "(Cpu, Mem, " << Word << ", " << std::dec << D << "u, " << A << "u, " << Disp << ", " << GqrIdx
                    << "u, " << Single << ", " << Update << ");");
        } else if (OpCode == 4u) {
            const uint32_t B = (W >> 11) & 31u;
            const uint32_t C = (W >> 6) & 31u;
            const uint32_t Xo = (W >> 1) & 31u;
            const int Rc = static_cast<int>(W & 1u);
            const char* Fn = nullptr;
            switch (Xo) {
            case 10u: Fn = "SplatPsSum0"; break;
            case 11u: Fn = "SplatPsSum1"; break;
            case 12u: Fn = "SplatPsMuls0"; break;
            case 13u: Fn = "SplatPsMuls1"; break;
            case 14u: Fn = "SplatPsMadds0"; break;
            case 15u: Fn = "SplatPsMadds1"; break;
            case 20u: Fn = "SplatPsSub"; break;
            case 21u: Fn = "SplatPsAdd"; break;
            case 25u: Fn = "SplatPsMul"; break;
            case 28u: Fn = "SplatPsMsub"; break;
            case 29u: Fn = "SplatPsMadd"; break;
            default: break;
            }
            if (Fn) {
                EMIT(Fn << "(Cpu, Mem, " << Word << ", " << std::dec << D << "u, " << A << "u, " << B << "u, " << C
                        << "u, " << Rc << ");");
            } else {
                EMIT("SplatPsMem(Cpu, Mem, " << Word << ");");
            }
        } else {
            EMIT("SplatPsMem(Cpu, Mem, " << Word << ");");
        }
        return;
    }
    case Opcode::Trap: {
        char Text[48];
        std::snprintf(Text, sizeof(Text), "0x%08Xu, 0x%08Xu", static_cast<uint32_t>(ImmVal(0)),
                      static_cast<uint32_t>(ImmVal(1)));
        EMIT(Rt << "Trap(Cpu, " << Text << ");");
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
    case Opcode::FAbs: EMIT(Dst << " = " << MathNs << "fabs(" << Op(0) << ");"); return;
    case Opcode::FSqrt: EMIT(Dst << " = " << MathNs << "sqrt(" << Op(0) << ");"); return;
    case Opcode::FRound: EMIT(Dst << " = " << Rt << "FRound(" << Op(0) << ");"); return;
    case Opcode::FMadd:
        EMIT(Dst << " = " << MathNs << "fma(" << Op(0) << ", " << Op(1) << ", " << Op(2) << ");");
        return;
    case Opcode::FMsub:
        EMIT(Dst << " = " << MathNs << "fma(" << Op(0) << ", " << Op(1) << ", -(" << Op(2) << "));");
        return;
    case Opcode::FNmadd:
        EMIT(Dst << " = -" << MathNs << "fma(" << Op(0) << ", " << Op(1) << ", " << Op(2) << ");");
        return;
    case Opcode::FNmsub:
        EMIT(Dst << " = -" << MathNs << "fma(" << Op(0) << ", " << Op(1) << ", -(" << Op(2) << "));");
        return;
    case Opcode::FCvtToInt: EMIT(Dst << " = (uint32_t)(int32_t)" << Op(0) << ";"); return;
    case Opcode::FCvtToIntZero:
        if (Config.EmitC)
            EMIT("SplatFctiwzPtr(Cpu, &" << Dst << ", " << Op(0) << ", " << Op(1) << " != 0);");
        else
            EMIT("Fctiwz(Cpu, " << Dst << ", " << Op(0) << ", " << Op(1) << " != 0);");
        return;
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
