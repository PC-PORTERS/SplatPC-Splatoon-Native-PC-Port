#include "Ppc/Semantics.hpp"

namespace SplatPortEngine::Recompiler::Ppc {
namespace Detail {

using namespace Ir;

static VReg MakeEa(const Instruction& Insn, IrBuilder& B, bool Indexed) {
    const IrOperand BaseA = Insn.Ra ? Reg(VReg::Gpr(Insn.Ra)) : Imm(0u);
    const IrOperand Offset = Indexed ? Reg(VReg::Gpr(Insn.Rb)) : Imm(static_cast<uint32_t>(Insn.Imm));
    return B.CreateAdd(BaseA, Offset, Insn.Addr);
}

static bool EmitLoad(const Instruction& Insn, IrBuilder& B, Opcode Op, bool IsFpr, bool Indexed, bool Update) {
    const VReg Ea = MakeEa(Insn, B, Indexed);
    B.Emit(Op, IsFpr ? VReg::Fpr(Insn.Rd) : VReg::Gpr(Insn.Rd), {Reg(Ea)}, Insn.Addr);
    if (Update) B.Emit(Opcode::Move, VReg::Gpr(Insn.Ra), {Reg(Ea)}, Insn.Addr);
    return true;
}

static bool EmitStore(const Instruction& Insn, IrBuilder& B, Opcode Op, bool IsFpr, bool Indexed, bool Update) {
    const VReg Ea = MakeEa(Insn, B, Indexed);
    const VReg Src = IsFpr ? VReg::Fpr(Insn.Rd) : VReg::Gpr(Insn.Rd);
    B.EmitVoid(Op, {Reg(Src), Reg(Ea)}, Insn.Addr);
    if (Update) B.Emit(Opcode::Move, VReg::Gpr(Insn.Ra), {Reg(Ea)}, Insn.Addr);
    return true;
}

} // namespace Detail

using namespace Ir;

bool LowerLoad(const Instruction& Insn, IrBuilder& B, IrFunction& F) {
    const uint32_t Ga = Insn.Addr;
    if (Insn.MnemonicKind == Mnemonic::LwarX) {
        const VReg Ea = Detail::MakeEa(Insn, B, true);
        B.Emit(Opcode::LoadReserve32, VReg::Gpr(Insn.Rd), {Reg(Ea)}, Ga);
        return true;
    }

    if (Insn.MnemonicKind == Mnemonic::LswI) {
        const uint32_t Count = Insn.Rb ? Insn.Rb : 32u;
        const uint32_t Registers = (Count + 3u) / 4u;
        if (Insn.Rd == 0 && Insn.Ra == 0) return false;
        for (uint32_t N = 0; N < Registers; ++N) {
            if (Insn.Ra && ((Insn.Rd + N) & 31u) == Insn.Ra) return false;
        }
        const VReg Base = B.CreateAdd(Insn.Ra ? Reg(VReg::Gpr(Insn.Ra)) : Imm(0u), Imm(0u), Ga);
        for (uint32_t N = 0; N < Count; ++N) {
            const VReg Dst = VReg::Gpr((Insn.Rd + N / 4u) & 31u);
            if (N % 4u == 0) B.Emit(Opcode::Move, Dst, {Imm(0u)}, Ga);
            const VReg Ea = B.CreateAdd(Reg(Base), Imm(N), Ga);
            const VReg Byte = F.AllocTemp();
            B.Emit(Opcode::Load8, Byte, {Reg(Ea)}, Ga);
            const VReg Shifted = F.AllocTemp();
            B.Emit(Opcode::Shl, Shifted, {Reg(Byte), Imm(24u - (N % 4u) * 8u)}, Ga);
            B.Emit(Opcode::Or, Dst, {Reg(Dst), Reg(Shifted)}, Ga);
        }
        return true;
    }

    switch (Insn.MnemonicKind) {
    case Mnemonic::Lbz: return Detail::EmitLoad(Insn, B, Opcode::Load8, false, false, false);
    case Mnemonic::LbzU: return Detail::EmitLoad(Insn, B, Opcode::Load8, false, false, true);
    case Mnemonic::LbzX: return Detail::EmitLoad(Insn, B, Opcode::Load8, false, true, false);
    case Mnemonic::LbzUX: return Detail::EmitLoad(Insn, B, Opcode::Load8, false, true, true);
    case Mnemonic::Lhz: return Detail::EmitLoad(Insn, B, Opcode::Load16, false, false, false);
    case Mnemonic::LhzU: return Detail::EmitLoad(Insn, B, Opcode::Load16, false, false, true);
    case Mnemonic::LhzX: return Detail::EmitLoad(Insn, B, Opcode::Load16, false, true, false);
    case Mnemonic::LhzUX: return Detail::EmitLoad(Insn, B, Opcode::Load16, false, true, true);
    case Mnemonic::Lha: return Detail::EmitLoad(Insn, B, Opcode::Load16S, false, false, false);
    case Mnemonic::LhaU: return Detail::EmitLoad(Insn, B, Opcode::Load16S, false, false, true);
    case Mnemonic::LhaX: return Detail::EmitLoad(Insn, B, Opcode::Load16S, false, true, false);
    case Mnemonic::LhaUX: return Detail::EmitLoad(Insn, B, Opcode::Load16S, false, true, true);
    case Mnemonic::Lwz: return Detail::EmitLoad(Insn, B, Opcode::Load32, false, false, false);
    case Mnemonic::LwzU: return Detail::EmitLoad(Insn, B, Opcode::Load32, false, false, true);
    case Mnemonic::LwzX: return Detail::EmitLoad(Insn, B, Opcode::Load32, false, true, false);
    case Mnemonic::LwzUX: return Detail::EmitLoad(Insn, B, Opcode::Load32, false, true, true);
    case Mnemonic::Lfs: return Detail::EmitLoad(Insn, B, Opcode::LoadFloat32, true, false, false);
    case Mnemonic::LfsU: return Detail::EmitLoad(Insn, B, Opcode::LoadFloat32, true, false, true);
    case Mnemonic::LfsX: return Detail::EmitLoad(Insn, B, Opcode::LoadFloat32, true, true, false);
    case Mnemonic::LfsUX: return Detail::EmitLoad(Insn, B, Opcode::LoadFloat32, true, true, true);
    case Mnemonic::Lfd: return Detail::EmitLoad(Insn, B, Opcode::LoadFloat64, true, false, false);
    case Mnemonic::LfdU: return Detail::EmitLoad(Insn, B, Opcode::LoadFloat64, true, false, true);
    case Mnemonic::LfdX: return Detail::EmitLoad(Insn, B, Opcode::LoadFloat64, true, true, false);
    case Mnemonic::LfdUX: return Detail::EmitLoad(Insn, B, Opcode::LoadFloat64, true, true, true);
    case Mnemonic::LhbrX: return Detail::EmitLoad(Insn, B, Opcode::Load16Reversed, false, true, false);
    case Mnemonic::LwbrX: return Detail::EmitLoad(Insn, B, Opcode::Load32Reversed, false, true, false);
    default: B.CreateNop(Ga); return true;
    }
}

bool LowerStore(const Instruction& Insn, IrBuilder& B, IrFunction& F) {
    const uint32_t Ga = Insn.Addr;
    if (Insn.MnemonicKind == Mnemonic::StswI) {
        const uint32_t Count = Insn.Rb ? Insn.Rb : 32u;
        const VReg Base = B.CreateAdd(Insn.Ra ? Reg(VReg::Gpr(Insn.Ra)) : Imm(0u), Imm(0u), Ga);
        for (uint32_t N = 0; N < Count; ++N) {
            const VReg Src = VReg::Gpr((Insn.Rd + N / 4u) & 31u);
            const VReg Byte = F.AllocTemp();
            B.Emit(Opcode::Shr, Byte, {Reg(Src), Imm(24u - (N % 4u) * 8u)}, Ga);
            const VReg Ea = B.CreateAdd(Reg(Base), Imm(N), Ga);
            B.EmitVoid(Opcode::Store8, {Reg(Byte), Reg(Ea)}, Ga);
        }
        return true;
    }

    switch (Insn.MnemonicKind) {
    case Mnemonic::StfiwX: return Detail::EmitStore(Insn, B, Opcode::StoreFloatInteger32, true, true, false);
    case Mnemonic::StwcX: return Detail::EmitStore(Insn, B, Opcode::StoreConditional32, false, true, false);
    case Mnemonic::Stb: return Detail::EmitStore(Insn, B, Opcode::Store8, false, false, false);
    case Mnemonic::StbU: return Detail::EmitStore(Insn, B, Opcode::Store8, false, false, true);
    case Mnemonic::StbX: return Detail::EmitStore(Insn, B, Opcode::Store8, false, true, false);
    case Mnemonic::StbUX: return Detail::EmitStore(Insn, B, Opcode::Store8, false, true, true);
    case Mnemonic::Sth: return Detail::EmitStore(Insn, B, Opcode::Store16, false, false, false);
    case Mnemonic::SthU: return Detail::EmitStore(Insn, B, Opcode::Store16, false, false, true);
    case Mnemonic::SthX: return Detail::EmitStore(Insn, B, Opcode::Store16, false, true, false);
    case Mnemonic::SthUX: return Detail::EmitStore(Insn, B, Opcode::Store16, false, true, true);
    case Mnemonic::Stw: return Detail::EmitStore(Insn, B, Opcode::Store32, false, false, false);
    case Mnemonic::StwU: return Detail::EmitStore(Insn, B, Opcode::Store32, false, false, true);
    case Mnemonic::StwX: return Detail::EmitStore(Insn, B, Opcode::Store32, false, true, false);
    case Mnemonic::StwUX: return Detail::EmitStore(Insn, B, Opcode::Store32, false, true, true);
    case Mnemonic::Stfs: return Detail::EmitStore(Insn, B, Opcode::StoreFloat32, true, false, false);
    case Mnemonic::StfsU: return Detail::EmitStore(Insn, B, Opcode::StoreFloat32, true, false, true);
    case Mnemonic::StfsX: return Detail::EmitStore(Insn, B, Opcode::StoreFloat32, true, true, false);
    case Mnemonic::StfsUX: return Detail::EmitStore(Insn, B, Opcode::StoreFloat32, true, true, true);
    case Mnemonic::Stfd: return Detail::EmitStore(Insn, B, Opcode::StoreFloat64, true, false, false);
    case Mnemonic::StfdU: return Detail::EmitStore(Insn, B, Opcode::StoreFloat64, true, false, true);
    case Mnemonic::StfdX: return Detail::EmitStore(Insn, B, Opcode::StoreFloat64, true, true, false);
    case Mnemonic::StfdUX: return Detail::EmitStore(Insn, B, Opcode::StoreFloat64, true, true, true);
    case Mnemonic::SthbrX: return Detail::EmitStore(Insn, B, Opcode::Store16Reversed, false, true, false);
    case Mnemonic::StwbrX: return Detail::EmitStore(Insn, B, Opcode::Store32Reversed, false, true, false);
    default: B.CreateNop(Ga); return true;
    }
}

} // namespace SplatPortEngine::Recompiler::Ppc
