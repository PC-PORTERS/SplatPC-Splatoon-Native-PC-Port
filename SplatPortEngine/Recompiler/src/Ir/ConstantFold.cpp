#include "Ir/OptimizerDetail.hpp"

namespace SplatPortEngine::Recompiler::Ir::Detail {

bool IsDroppable(Opcode Op) {
    switch (Op) {
    case Opcode::Add:
    case Opcode::Sub:
    case Opcode::Mul:
    case Opcode::MulHigh:
    case Opcode::MulHighU:
    case Opcode::Div:
    case Opcode::DivU:
    case Opcode::Neg:
    case Opcode::Abs:
    case Opcode::And:
    case Opcode::Or:
    case Opcode::Xor:
    case Opcode::Not:
    case Opcode::Shl:
    case Opcode::Shr:
    case Opcode::Sar:
    case Opcode::RotLeft:
    case Opcode::RotRight:
    case Opcode::CountLeadingZeros:
    case Opcode::CountLeadingOnes:
    case Opcode::PopCount:
    case Opcode::ExtractBits:
    case Opcode::CmpSigned:
    case Opcode::CmpUnsigned:
    case Opcode::CmpFloat:
    case Opcode::Move:
    case Opcode::ZeroExtend:
    case Opcode::SignExtend:
    case Opcode::AddCarryIn:
    case Opcode::CarryFromAdd:
    case Opcode::Load8:
    case Opcode::Load8S:
    case Opcode::Load16:
    case Opcode::Load16S:
    case Opcode::Load32:
    case Opcode::Load64:
    case Opcode::LoadFloat32:
    case Opcode::LoadFloat64:
    case Opcode::Load16Reversed:
    case Opcode::Load32Reversed: return true;
    default: return false;
    }
}

bool IsShareable(Opcode Op) {
    switch (Op) {
    case Opcode::Load8:
    case Opcode::Load8S:
    case Opcode::Load16:
    case Opcode::Load16S:
    case Opcode::Load32:
    case Opcode::Load64:
    case Opcode::LoadFloat32:
    case Opcode::LoadFloat64:
    case Opcode::Load16Reversed:
    case Opcode::Load32Reversed: return false;
    default: return IsDroppable(Op);
    }
}

bool IsFoldable(Opcode Op) {
    switch (Op) {
    case Opcode::Add:
    case Opcode::Sub:
    case Opcode::Mul:
    case Opcode::And:
    case Opcode::Or:
    case Opcode::Xor:
    case Opcode::Not:
    case Opcode::Shl:
    case Opcode::Shr:
    case Opcode::Sar:
    case Opcode::Move:
    case Opcode::CmpSigned:
    case Opcode::CmpUnsigned: return true;
    default: return false;
    }
}

std::optional<uint64_t> FoldConstants(Opcode Op, const std::vector<uint64_t>& Args) {
    switch (Op) {
    case Opcode::Move: return Args.at(0);
    case Opcode::Not: return ~Args.at(0);
    case Opcode::Add: return Args.at(0) + Args.at(1);
    case Opcode::Sub: return Args.at(0) - Args.at(1);
    case Opcode::Mul: return uint64_t(uint32_t(Args.at(0)) * uint32_t(Args.at(1)));
    case Opcode::And: return Args.at(0) & Args.at(1);
    case Opcode::Or: return Args.at(0) | Args.at(1);
    case Opcode::Xor: return Args.at(0) ^ Args.at(1);
    case Opcode::Shl: return uint32_t(Args.at(0)) << (Args.at(1) & 31u);
    case Opcode::Shr: return uint32_t(Args.at(0)) >> (Args.at(1) & 31u);
    case Opcode::Sar: return uint32_t(int32_t(uint32_t(Args.at(0))) >> (Args.at(1) & 31u));
    case Opcode::CmpSigned: {
        const int32_t X = int32_t(uint32_t(Args.at(0))), Y = int32_t(uint32_t(Args.at(1)));
        return X < Y ? 8u : X > Y ? 4u : 2u;
    }
    case Opcode::CmpUnsigned: {
        const uint32_t X = uint32_t(Args.at(0)), Y = uint32_t(Args.at(1));
        return X < Y ? 8u : X > Y ? 4u : 2u;
    }
    default: return std::nullopt;
    }
}

} // namespace SplatPortEngine::Recompiler::Ir::Detail
