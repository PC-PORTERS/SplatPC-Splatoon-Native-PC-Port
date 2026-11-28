#include "Ppc/DecoderDetail.hpp"
#include <iomanip>
#include <sstream>

namespace SplatPortEngine::Recompiler::Ppc {
namespace Detail {

Mnemonic ClassifyPrimary(uint32_t Word, Instruction& Out) noexcept {
    const uint32_t Op = Field(Word, 0, 5);

    Out.Rd = static_cast<uint8_t>(Field(Word, 6, 10));
    Out.Ra = static_cast<uint8_t>(Field(Word, 11, 15));
    Out.Rb = static_cast<uint8_t>(Field(Word, 16, 20));
    Out.Imm = SignExtend16(Field(Word, 16, 31));
    Out.Uimm = Field(Word, 16, 31);
    Out.Rc = false;
    Out.Oe = false;

    switch (Op) {
    case 10: Out.Class = InstrClass::Integer; return Mnemonic::CmpLI;
    case 11: Out.Class = InstrClass::Integer; return Mnemonic::CmpI;
    case 12: Out.Class = InstrClass::Integer; return Mnemonic::AddIC;
    case 13:
        Out.Class = InstrClass::Integer;
        Out.Rc = true;
        return Mnemonic::AddIC;
    case 14: Out.Class = InstrClass::Integer; return Out.Ra == 0 ? Mnemonic::Li : Mnemonic::AddI;
    case 15: Out.Class = InstrClass::Integer; return Out.Ra == 0 ? Mnemonic::Lis : Mnemonic::AddIS;
    case 16: {
        Out.Class = InstrClass::Branch;
        Out.Bo = Out.Rd;
        Out.Bi = Out.Ra;
        Out.Aa = Bit(Word, 30) != 0;
        Out.Lk = Bit(Word, 31) != 0;
        const int32_t Disp = SignExtend(Field(Word, 16, 29) << 2, 16);
        Out.BranchOffset = Disp;
        Out.Target = Out.Aa ? static_cast<uint32_t>(Disp) : Out.Addr + static_cast<uint32_t>(Disp);
        if (Out.Aa && Out.Lk) return Mnemonic::Bcla;
        if (Out.Aa) return Mnemonic::Bca;
        if (Out.Lk) return Mnemonic::Bcl;
        return Mnemonic::Bc;
    }
    case 18: {
        Out.Class = InstrClass::Branch;
        Out.Aa = Bit(Word, 30) != 0;
        Out.Lk = Bit(Word, 31) != 0;
        const int32_t Disp = SignExtend(Field(Word, 6, 29) << 2, 26);
        Out.BranchOffset = Disp;
        Out.Target = Out.Aa ? static_cast<uint32_t>(Disp) : Out.Addr + static_cast<uint32_t>(Disp);
        if (Out.Aa && Out.Lk) return Mnemonic::Bla;
        if (Out.Aa) return Mnemonic::Ba;
        if (Out.Lk) return Mnemonic::Bl;
        return Mnemonic::B;
    }
    case 20:
        Out.Class = InstrClass::Rotate;
        Out.Sh = Out.Rb;
        Out.Mb = static_cast<uint8_t>(Field(Word, 21, 25));
        Out.Me = static_cast<uint8_t>(Field(Word, 26, 30));
        Out.Rc = Bit(Word, 31) != 0;
        return Mnemonic::Rlwimi;
    case 21:
        Out.Class = InstrClass::Rotate;
        Out.Sh = Out.Rb;
        Out.Mb = static_cast<uint8_t>(Field(Word, 21, 25));
        Out.Me = static_cast<uint8_t>(Field(Word, 26, 30));
        Out.Rc = Bit(Word, 31) != 0;
        return Mnemonic::Rlwinm;
    case 23:
        Out.Class = InstrClass::Rotate;
        Out.Mb = static_cast<uint8_t>(Field(Word, 21, 25));
        Out.Me = static_cast<uint8_t>(Field(Word, 26, 30));
        Out.Rc = Bit(Word, 31) != 0;
        return Mnemonic::Rlwnm;
    case 24: Out.Class = InstrClass::Integer; return Mnemonic::OrI;
    case 25: Out.Class = InstrClass::Integer; return Mnemonic::OrIS;
    case 26: Out.Class = InstrClass::Integer; return Mnemonic::XorI;
    case 27: Out.Class = InstrClass::Integer; return Mnemonic::XorIS;
    case 28:
        Out.Class = InstrClass::Integer;
        Out.Rc = true;
        return Mnemonic::AndI;
    case 29:
        Out.Class = InstrClass::Integer;
        Out.Rc = true;
        return Mnemonic::AndIS;
    case 32: Out.Class = InstrClass::Load; return Mnemonic::Lwz;
    case 33: Out.Class = InstrClass::Load; return Mnemonic::LwzU;
    case 34: Out.Class = InstrClass::Load; return Mnemonic::Lbz;
    case 35: Out.Class = InstrClass::Load; return Mnemonic::LbzU;
    case 36: Out.Class = InstrClass::Store; return Mnemonic::Stw;
    case 37: Out.Class = InstrClass::Store; return Mnemonic::StwU;
    case 38: Out.Class = InstrClass::Store; return Mnemonic::Stb;
    case 39: Out.Class = InstrClass::Store; return Mnemonic::StbU;
    case 40: Out.Class = InstrClass::Load; return Mnemonic::Lhz;
    case 41: Out.Class = InstrClass::Load; return Mnemonic::LhzU;
    case 42: Out.Class = InstrClass::Load; return Mnemonic::Lha;
    case 43: Out.Class = InstrClass::Load; return Mnemonic::LhaU;
    case 44: Out.Class = InstrClass::Store; return Mnemonic::Sth;
    case 45: Out.Class = InstrClass::Store; return Mnemonic::SthU;
    case 46: Out.Class = InstrClass::LoadMultiple; return Mnemonic::Lmw;
    case 47: Out.Class = InstrClass::StoreMultiple; return Mnemonic::Stmw;
    case 48: Out.Class = InstrClass::Load; return Mnemonic::Lfs;
    case 49: Out.Class = InstrClass::Load; return Mnemonic::LfsU;
    case 50: Out.Class = InstrClass::Load; return Mnemonic::Lfd;
    case 51: Out.Class = InstrClass::Load; return Mnemonic::LfdU;
    case 52: Out.Class = InstrClass::Store; return Mnemonic::Stfs;
    case 53: Out.Class = InstrClass::Store; return Mnemonic::StfsU;
    case 54: Out.Class = InstrClass::Store; return Mnemonic::Stfd;
    case 55: Out.Class = InstrClass::Store; return Mnemonic::StfdU;
    default: return Mnemonic::Unknown;
    }
}

Mnemonic DecodePaired(uint32_t Word, uint32_t Op) noexcept {
    switch (Op) {
    case 56: return Mnemonic::PsqL;
    case 57: return Mnemonic::PsqLU;
    case 60: return Mnemonic::PsqSt;
    case 61: return Mnemonic::PsqStU;
    default: break;
    }
    switch (Field(Word, 25, 30)) {
    case 6: return Mnemonic::PsqLX;
    case 7: return Mnemonic::PsqStX;
    case 38: return Mnemonic::PsqLUX;
    case 39: return Mnemonic::PsqStUX;
    default: break;
    }
    switch (Field(Word, 26, 30)) {
    case 10: return Mnemonic::PsSum0;
    case 11: return Mnemonic::PsSum1;
    case 12: return Mnemonic::PsMulS0;
    case 13: return Mnemonic::PsMulS1;
    case 14: return Mnemonic::PsMAddS0;
    case 15: return Mnemonic::PsMAddS1;
    case 18: return Mnemonic::PsDiv;
    case 20: return Mnemonic::PsSub;
    case 21: return Mnemonic::PsAdd;
    case 23: return Mnemonic::PsSel;
    case 24: return Mnemonic::PsRes;
    case 25: return Mnemonic::PsMul;
    case 26: return Mnemonic::PsRSqrtE;
    case 28: return Mnemonic::PsMSub;
    case 29: return Mnemonic::PsMAdd;
    case 30: return Mnemonic::PsNMSub;
    case 31: return Mnemonic::PsNMAdd;
    default: break;
    }
    switch (Field(Word, 21, 30)) {
    case 0: return Mnemonic::PsCmpU0;
    case 32: return Mnemonic::PsCmpO0;
    case 64: return Mnemonic::PsCmpU1;
    case 96: return Mnemonic::PsCmpO1;
    case 40: return Mnemonic::PsNeg;
    case 72: return Mnemonic::PsMov;
    case 136: return Mnemonic::PsNAbs;
    case 264: return Mnemonic::PsAbs;
    case 528: return Mnemonic::PsMerge00;
    case 560: return Mnemonic::PsMerge01;
    case 592: return Mnemonic::PsMerge10;
    case 624: return Mnemonic::PsMerge11;
    default: return Mnemonic::Unknown;
    }
}

} // namespace Detail

std::optional<Instruction> Decode(uint32_t Word, uint32_t Pc) noexcept {
    if (Word == 0x60000000u) {
        Instruction Nop;
        Nop.Addr = Pc;
        Nop.Word = Word;
        Nop.MnemonicKind = Mnemonic::Nop;
        Nop.Class = InstrClass::Integer;
        return Nop;
    }

    Instruction Out;
    Out.Addr = Pc;
    Out.Word = Word;

    const uint32_t Op = Field(Word, 0, 5);
    switch (Op) {
    case 3:
        Out.Class = InstrClass::System;
        Out.MnemonicKind = Mnemonic::Twi;
        break;
    case 7:
        Out.Class = InstrClass::Integer;
        Out.MnemonicKind = Mnemonic::MullI;
        break;
    case 8:
        Out.Class = InstrClass::Integer;
        Out.MnemonicKind = Mnemonic::SubFIC;
        break;
    case 17:
        Out.Class = InstrClass::System;
        Out.MnemonicKind = Mnemonic::Sc;
        break;
    case 19: Out.MnemonicKind = Detail::DecodeOp19(Word, Out); break;
    case 31: Out.MnemonicKind = Detail::DecodeOp31(Word, Out); break;
    case 59: Out.MnemonicKind = Detail::DecodeOp59(Word, Out); break;
    case 63: Out.MnemonicKind = Detail::DecodeOp63(Word, Out); break;
    case 4:
    case 56:
    case 57:
    case 60:
    case 61:
        Out.Class = InstrClass::Paired;
        Out.MnemonicKind = Detail::DecodePaired(Word, Op);
        break;
    default: Out.MnemonicKind = Detail::ClassifyPrimary(Word, Out); break;
    }

    if (Op != 19 && Op != 31 && Op != 59 && Op != 63) {
        Out.Rd = static_cast<uint8_t>(Field(Word, 6, 10));
        Out.Ra = static_cast<uint8_t>(Field(Word, 11, 15));
        Out.Rb = static_cast<uint8_t>(Field(Word, 16, 20));
        Out.Imm = SignExtend16(Field(Word, 16, 31));
        Out.Uimm = Field(Word, 16, 31);
    }

    return Out;
}

std::vector<Instruction> DecodeBlock(std::span<const uint8_t> Bytes, uint32_t BaseAddr) {
    std::vector<Instruction> Result;
    Result.reserve(Bytes.size() / 4);
    for (size_t I = 0; I + 4 <= Bytes.size(); I += 4) {
        const uint32_t Word = (uint32_t(Bytes[I]) << 24) | (uint32_t(Bytes[I + 1]) << 16) |
                              (uint32_t(Bytes[I + 2]) << 8) | uint32_t(Bytes[I + 3]);
        if (auto Insn = Decode(Word, BaseAddr + static_cast<uint32_t>(I))) {
            Result.push_back(*Insn);
        }
    }
    return Result;
}

std::string Disassemble(const Instruction& Insn) {
    std::ostringstream Oss;
    Oss << std::hex << std::setw(8) << std::setfill('0') << Insn.Addr << ": " << std::setw(8) << Insn.Word;
    return Oss.str();
}

} // namespace SplatPortEngine::Recompiler::Ppc
