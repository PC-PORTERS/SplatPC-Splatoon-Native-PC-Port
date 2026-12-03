#include "Ppc/DecoderDetail.hpp"

namespace SplatPortEngine::Recompiler::Ppc::Detail {

Mnemonic DecodeOp19(uint32_t Word, Instruction& Out) noexcept {
    Out.Class = InstrClass::Branch;
    Out.Bo = static_cast<uint8_t>(Field(Word, 6, 10));
    Out.Bi = static_cast<uint8_t>(Field(Word, 11, 15));
    Out.Lk = Bit(Word, 31) != 0;
    switch (Field(Word, 21, 30)) {
    case 16:
        if (Out.Bo == 20) return Out.Lk ? Mnemonic::BlrL : Mnemonic::Blr;
        return Out.Lk ? Mnemonic::BclrL : Mnemonic::Bclr;
    case 528: return Out.Lk ? Mnemonic::BctrL : Mnemonic::Bctr;
    case 0: Out.Class = InstrClass::Integer; return Mnemonic::MCrf;
    default: return Mnemonic::Unknown;
    }
}

Mnemonic DecodeOp31(uint32_t Word, Instruction& Out) noexcept {
    Out.Class = InstrClass::Integer;
    Out.Rd = static_cast<uint8_t>(Field(Word, 6, 10));
    Out.Ra = static_cast<uint8_t>(Field(Word, 11, 15));
    Out.Rb = static_cast<uint8_t>(Field(Word, 16, 20));
    Out.Rc = Bit(Word, 31) != 0;
    Out.Oe = false;

    uint32_t Xop = Field(Word, 21, 30);
    // Only XO-form arithmetic uses bit 21 as OE instead of part of the opcode.
    switch (Xop & 0x1FFu) {
    case 8:
    case 10:
    case 40:
    case 104:
    case 136:
    case 138:
    case 200:
    case 202:
    case 232:
    case 234:
    case 235:
    case 266:
    case 459:
    case 491:
        Out.Oe = Bit(Word, 21) != 0;
        Xop &= 0x1FFu;
        break;
    default: break;
    }

    switch (Xop) {
    case 0: return Mnemonic::Cmp;
    case 4: Out.Class = InstrClass::System; return Mnemonic::Tw;
    case 8: return Mnemonic::SubFC;
    case 10: return Mnemonic::AddC;
    case 11: return Mnemonic::MulHWU;
    case 19: return Mnemonic::MfCr;
    case 20: Out.Class = InstrClass::Load; return Mnemonic::LwarX;
    case 23: Out.Class = InstrClass::Load; return Mnemonic::LwzX;
    case 24: Out.Class = InstrClass::Rotate; return Mnemonic::Slw;
    case 26: return Mnemonic::CntLZW;
    case 28: return Mnemonic::And;
    case 32: return Mnemonic::CmpL;
    case 40: return Mnemonic::SubF;
    case 54: Out.Class = InstrClass::CacheControl; return Mnemonic::Dcbst;
    case 55: Out.Class = InstrClass::Load; return Mnemonic::LwzUX;
    case 60: return Mnemonic::AndC;
    case 75: return Mnemonic::MulHW;
    case 86: Out.Class = InstrClass::CacheControl; return Mnemonic::Dcbf;
    case 87: Out.Class = InstrClass::Load; return Mnemonic::LbzX;
    case 104: return Mnemonic::Neg;
    case 119: Out.Class = InstrClass::Load; return Mnemonic::LbzUX;
    case 124: return Mnemonic::Nor;
    case 136: return Mnemonic::SubFE;
    case 138: return Mnemonic::AddE;
    case 144: return Mnemonic::MtCrf;
    case 146: Out.Class = InstrClass::System; return Mnemonic::MtMsr;
    case 150: Out.Class = InstrClass::Store; return Out.Rc ? Mnemonic::StwcX : Mnemonic::Unknown;
    case 151: Out.Class = InstrClass::Store; return Mnemonic::StwX;
    case 183: Out.Class = InstrClass::Store; return Mnemonic::StwUX;
    case 200: return Mnemonic::SubFZE;
    case 202: return Mnemonic::AddZE;
    case 215: Out.Class = InstrClass::Store; return Mnemonic::StbX;
    case 232: return Mnemonic::SubFME;
    case 234: return Mnemonic::AddME;
    case 235: return Mnemonic::MullW;
    case 247: Out.Class = InstrClass::Store; return Mnemonic::StbUX;
    case 266: return Mnemonic::Add;
    case 279: Out.Class = InstrClass::Load; return Mnemonic::LhzX;
    case 284: return Mnemonic::Eqv;
    case 311: Out.Class = InstrClass::Load; return Mnemonic::LhzUX;
    case 316: return Mnemonic::Xor;

    case 339: {
        const uint32_t SprRaw = SprField(Word);
        Out.SprNum = static_cast<uint8_t>(SprRaw & 0xFFu);
        if (SprRaw == Spr::Lr) return Mnemonic::MfLr;
        if (SprRaw == Spr::Ctr) return Mnemonic::MfCtr;
        if (SprRaw == Spr::Xer) return Mnemonic::MfXer;
        return Mnemonic::MfSpr;
    }
    case 343: Out.Class = InstrClass::Load; return Mnemonic::LhaX;
    case 375: Out.Class = InstrClass::Load; return Mnemonic::LhaUX;
    case 407: Out.Class = InstrClass::Store; return Mnemonic::SthX;
    case 412: return Mnemonic::OrC;
    case 439: Out.Class = InstrClass::Store; return Mnemonic::SthUX;
    case 444: return Out.Rd == Out.Rb ? Mnemonic::Mr : Mnemonic::Or;
    case 459: return Mnemonic::DivWU;

    case 467: {
        const uint32_t SprRaw = SprField(Word);
        Out.SprNum = static_cast<uint8_t>(SprRaw & 0xFFu);
        if (SprRaw == Spr::Lr) return Mnemonic::MtLr;
        if (SprRaw == Spr::Ctr) return Mnemonic::MtCtr;
        if (SprRaw == Spr::Xer) return Mnemonic::MtXer;
        return Mnemonic::MtSpr;
    }
    case 476: return Out.Rd == Out.Rb ? Mnemonic::Not : Mnemonic::Nand;
    case 491: return Mnemonic::DivW;
    case 512: return Mnemonic::MCrXr;
    case 534: Out.Class = InstrClass::Load; return Mnemonic::LwbrX;
    case 535: Out.Class = InstrClass::Load; return Mnemonic::LfsX;
    case 536: Out.Class = InstrClass::Rotate; return Mnemonic::Srw;
    case 567: Out.Class = InstrClass::Load; return Mnemonic::LfsUX;
    case 597: Out.Class = InstrClass::Load; return Mnemonic::LswI;
    case 599: Out.Class = InstrClass::Load; return Mnemonic::LfdX;
    case 631: Out.Class = InstrClass::Load; return Mnemonic::LfdUX;
    case 662: Out.Class = InstrClass::Store; return Mnemonic::StwbrX;
    case 663: Out.Class = InstrClass::Store; return Mnemonic::StfsX;
    case 695: Out.Class = InstrClass::Store; return Mnemonic::StfsUX;
    case 725: Out.Class = InstrClass::Store; return Mnemonic::StswI;
    case 727: Out.Class = InstrClass::Store; return Mnemonic::StfdX;
    case 759: Out.Class = InstrClass::Store; return Mnemonic::StfdUX;
    case 792: Out.Class = InstrClass::Rotate; return Mnemonic::Sraw;
    case 824:
        Out.Class = InstrClass::Rotate;
        Out.Sh = static_cast<uint8_t>(Field(Word, 16, 20));
        return Mnemonic::SrawI;
    case 854: Out.Class = InstrClass::System; return Mnemonic::Eieio;
    case 922: return Mnemonic::ExtSH;
    case 954: return Mnemonic::ExtSB;
    case 982: Out.Class = InstrClass::CacheControl; return Mnemonic::Icbi;
    case 983: Out.Class = InstrClass::Store; return Mnemonic::StfiwX;
    case 1014: Out.Class = InstrClass::CacheControl; return Mnemonic::Dcbz;
    default: return Mnemonic::Unknown;
    }
}

Mnemonic DecodeOp59(uint32_t Word, Instruction& Out) noexcept {
    Out.Class = InstrClass::Float;
    Out.Rd = static_cast<uint8_t>(Field(Word, 6, 10));
    Out.Ra = static_cast<uint8_t>(Field(Word, 11, 15));
    Out.Rb = static_cast<uint8_t>(Field(Word, 16, 20));
    Out.RcReg = static_cast<uint8_t>(Field(Word, 21, 25));
    Out.Rc = Bit(Word, 31) != 0;
    switch (Field(Word, 26, 30)) {
    case 18: return Mnemonic::FDivS;
    case 20: return Mnemonic::FSubS;
    case 21: return Mnemonic::FAddS;
    case 22: return Mnemonic::FSqrtS;
    case 24: return Mnemonic::FRes;
    case 25: return Mnemonic::FMulS;
    case 26: return Mnemonic::FRSqrtE;
    case 28: return Mnemonic::FMSubS;
    case 29: return Mnemonic::FMAddS;
    case 30: return Mnemonic::FNMSubS;
    case 31: return Mnemonic::FNMAddS;
    default: return Mnemonic::Unknown;
    }
}

Mnemonic DecodeOp63(uint32_t Word, Instruction& Out) noexcept {
    Out.Class = InstrClass::Float;
    Out.Rd = static_cast<uint8_t>(Field(Word, 6, 10));
    Out.Ra = static_cast<uint8_t>(Field(Word, 11, 15));
    Out.Rb = static_cast<uint8_t>(Field(Word, 16, 20));
    Out.RcReg = static_cast<uint8_t>(Field(Word, 21, 25));
    Out.Rc = Bit(Word, 31) != 0;

    switch (Field(Word, 21, 30)) {
    case 0: Out.Crf = static_cast<uint8_t>(Out.Rd >> 2); return Mnemonic::FCmpU;
    case 12: return Mnemonic::FRsp;
    case 14: return Mnemonic::FCtiw;
    case 15: return Mnemonic::FCtiwZ;
    case 32: Out.Crf = static_cast<uint8_t>(Out.Rd >> 2); return Mnemonic::FCmpO;
    case 40: return Mnemonic::FNeg;
    case 72: return Mnemonic::FMr;
    case 136: return Mnemonic::FNAbs;
    case 264: return Mnemonic::FAbs;
    default: break;
    }

    switch (Field(Word, 26, 30)) {
    case 18: return Mnemonic::FDiv;
    case 20: return Mnemonic::FSub;
    case 21: return Mnemonic::FAdd;
    case 22: return Mnemonic::FSqrt;
    case 23: return Mnemonic::FSel;
    case 25: return Mnemonic::FMul;
    case 26: return Mnemonic::FRSqrtE;
    case 28: return Mnemonic::FMSub;
    case 29: return Mnemonic::FMAdd;
    case 30: return Mnemonic::FNMSub;
    case 31: return Mnemonic::FNMAdd;
    default: return Mnemonic::Unknown;
    }
}

} // namespace SplatPortEngine::Recompiler::Ppc::Detail
