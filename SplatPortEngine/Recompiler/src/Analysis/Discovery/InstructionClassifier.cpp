#include "Analysis/DiscoveryDetail.hpp"

namespace SplatPortEngine::Recompiler::Analysis::Detail {

using Ppc::Mnemonic;

bool IsCompareMnemonic(Mnemonic M) {
    return M == Mnemonic::Cmp || M == Mnemonic::CmpI || M == Mnemonic::CmpL || M == Mnemonic::CmpLI;
}

bool IsFpArithmeticMnemonic(Mnemonic M) {
    switch (M) {
    case Mnemonic::FAdd:
    case Mnemonic::FAddS:
    case Mnemonic::FSub:
    case Mnemonic::FSubS:
    case Mnemonic::FMul:
    case Mnemonic::FMulS:
    case Mnemonic::FDiv:
    case Mnemonic::FDivS:
    case Mnemonic::FMAdd:
    case Mnemonic::FMAddS:
    case Mnemonic::FMSub:
    case Mnemonic::FMSubS:
    case Mnemonic::FNMAdd:
    case Mnemonic::FNMAddS:
    case Mnemonic::FNMSub:
    case Mnemonic::FNMSubS:
    case Mnemonic::FSel:
    case Mnemonic::FRsp:
    case Mnemonic::FCtiw:
    case Mnemonic::FCtiwZ:
    case Mnemonic::FAbs:
    case Mnemonic::FNAbs:
    case Mnemonic::FNeg:
    case Mnemonic::FMr: return true;
    default: return false;
    }
}

std::optional<uint8_t> SimpleDestinationReg(const Ppc::Instruction& Insn) {
    switch (Insn.MnemonicKind) {
    case Mnemonic::Mr:
    case Mnemonic::Rlwinm:
    case Mnemonic::OrI:
    case Mnemonic::OrIS:
    case Mnemonic::XorI:
    case Mnemonic::XorIS: return Insn.Ra;
    case Mnemonic::Li:
    case Mnemonic::Lis:
    case Mnemonic::AddI:
    case Mnemonic::AddIS:
    case Mnemonic::AddIC:
    case Mnemonic::Add:
    case Mnemonic::Lwz:
    case Mnemonic::LwzX: return Insn.Rd;
    default: return std::nullopt;
    }
}

std::optional<uint8_t> BodyDestinationReg(const Ppc::Instruction& Insn) {
    if (auto Reg = SimpleDestinationReg(Insn)) return Reg;
    switch (Insn.MnemonicKind) {
    case Mnemonic::AddC:
    case Mnemonic::AddE:
    case Mnemonic::AddME:
    case Mnemonic::AddZE:
    case Mnemonic::SubF:
    case Mnemonic::SubFC:
    case Mnemonic::SubFE:
    case Mnemonic::SubFIC:
    case Mnemonic::SubFME:
    case Mnemonic::SubFZE:
    case Mnemonic::Neg:
    case Mnemonic::MullI:
    case Mnemonic::MullW:
    case Mnemonic::MulHW:
    case Mnemonic::MulHWU:
    case Mnemonic::DivW:
    case Mnemonic::DivWU:
    case Mnemonic::Lhz:
    case Mnemonic::Lha: return Insn.Rd;
    case Mnemonic::And:
    case Mnemonic::AndC:
    case Mnemonic::Or:
    case Mnemonic::OrC:
    case Mnemonic::Xor:
    case Mnemonic::Nand:
    case Mnemonic::Nor:
    case Mnemonic::Eqv:
    case Mnemonic::AndI:
    case Mnemonic::AndIS:
    case Mnemonic::ExtSB:
    case Mnemonic::ExtSH:
    case Mnemonic::CntLZW:
    case Mnemonic::Rlwimi:
    case Mnemonic::Rlwnm:
    case Mnemonic::Slw:
    case Mnemonic::Srw:
    case Mnemonic::Sraw:
    case Mnemonic::SrawI: return Insn.Ra;
    default: return std::nullopt;
    }
}

} // namespace SplatPortEngine::Recompiler::Analysis::Detail
