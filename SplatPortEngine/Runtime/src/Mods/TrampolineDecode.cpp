#include "Mods/TrampolineDetail.hpp"

namespace SplatPortEngine::Runtime::Mods::TrampolineDetail {

static bool IsLegacyPrefix(uint8_t B) {
    switch (B) {
    case 0xF0:
    case 0xF2:
    case 0xF3:
    case 0x2E:
    case 0x36:
    case 0x3E:
    case 0x26:
    case 0x64:
    case 0x65:
    case 0x66:
    case 0x67: return true;
    default: return false;
    }
}

DecodedInstr DecodeX64Instr(const uint8_t* P, size_t MaxLen) {
    DecodedInstr Out{};
    if (MaxLen == 0) return Out;
    size_t I = 0;
    bool Has66 = false, Has67 = false, HasF3 = false;

    while (I < MaxLen && I < 4 && IsLegacyPrefix(P[I])) {
        if (P[I] == 0x66) Has66 = true;
        if (P[I] == 0x67) Has67 = true;
        if (P[I] == 0xF3) HasF3 = true;
        ++I;
    }
    if (I >= MaxLen) return Out;

    if (HasF3 && I + 3 <= MaxLen && P[I] == 0x0F && P[I + 1] == 0x1E && (P[I + 2] == 0xFA || P[I + 2] == 0xFB)) {
        Out.Len = I + 3;
        Out.Valid = true;
        return Out;
    }

    uint8_t Rex = 0;
    if ((P[I] & 0xF0u) == 0x40u) {
        Rex = P[I++];
        if (I >= MaxLen) return Out;
    }
    const bool RexW = (Rex & 0x08u) != 0;

    auto DecodeModrm = [&](size_t ImmBytes) -> bool {
        if (I >= MaxLen) return false;
        const uint8_t Modrm = P[I++];
        const uint8_t Mod = (Modrm >> 6) & 3u;
        const uint8_t Rm = Modrm & 7u;
        uint8_t SibBase = 0;
        bool HasSib = false;
        if (Mod != 3u && Rm == 4u) {
            if (I >= MaxLen) return false;
            SibBase = P[I++] & 7u;
            HasSib = true;
        }
        size_t Disp = 0;
        if (Mod == 0u && Rm == 5u) {
            Out.Kind = RelocKind::RipDisp32;
            Out.DispOffset = I;
            Disp = 4;
        } else if (Mod == 0u && HasSib && SibBase == 5u) {
            Disp = 4;
        } else if (Mod == 1u) {
            Disp = 1;
        } else if (Mod == 2u) {
            Disp = 4;
        }
        if (I + Disp + ImmBytes > MaxLen) return false;
        I += Disp + ImmBytes;
        Out.Len = I;
        Out.Valid = true;
        return true;
    };

    const uint8_t Op = P[I++];
    if (Rex == 0 && (Op == 0xC5 || Op == 0xC4)) {
        uint8_t Map = 1;
        if (Op == 0xC5) {
            if (I >= MaxLen) return Out;
            ++I;
        } else {
            if (I + 2 > MaxLen) return Out;
            Map = P[I] & 0x1Fu;
            I += 2;
        }
        if (I >= MaxLen) return Out;
        const uint8_t Vop = P[I++];
        if (Map == 1 && Vop == 0x77) {
            Out.Len = I;
            Out.Valid = true;
            return Out;
        }
        const size_t Imm = (Map == 3 || (Map == 1 && (Vop == 0x70 || Vop == 0x71 || Vop == 0x72 || Vop == 0x73 ||
                                                      Vop == 0xC2 || Vop == 0xC4 || Vop == 0xC5 || Vop == 0xC6)))
                               ? 1u
                               : 0u;
        DecodeModrm(Imm);
        return Out;
    }

    if (Op == 0x0F) {
        if (I >= MaxLen) return Out;
        const uint8_t Op2 = P[I++];
        if (Op2 == 0x38 || Op2 == 0x3A) {
            if (I >= MaxLen) return Out;
            ++I;
            DecodeModrm(Op2 == 0x3A ? 1u : 0u);
            return Out;
        }
        if (Op2 >= 0x80 && Op2 <= 0x8F) {
            if (I + 4 > MaxLen) return Out;
            Out.Kind = RelocKind::Rel32;
            Out.DispOffset = I;
            Out.Len = I + 4;
            Out.Valid = true;
            return Out;
        }
        if (Op2 == 0x05 || Op2 == 0x07 || Op2 == 0x0B || Op2 == 0x31 || Op2 == 0xA0 || Op2 == 0xA1 || Op2 == 0xA2 ||
            Op2 == 0xA8 || Op2 == 0xA9 || (Op2 >= 0xC8 && Op2 <= 0xCF)) {
            Out.Len = I;
            Out.Valid = true;
            return Out;
        }
        const size_t Imm = (Op2 == 0x70 || Op2 == 0x71 || Op2 == 0x72 || Op2 == 0x73 || Op2 == 0xA4 || Op2 == 0xAC ||
                            Op2 == 0xBA || Op2 == 0xC2 || Op2 == 0xC4 || Op2 == 0xC5 || Op2 == 0xC6)
                               ? 1u
                               : 0u;
        DecodeModrm(Imm);
        return Out;
    }

    if ((Op >= 0x40 && Op <= 0x5F) || Op == 0x90 || Op == 0x98 || Op == 0x99 || Op == 0x9C || Op == 0x9D ||
        Op == 0x9E || Op == 0x9F || Op == 0xC9 || Op == 0xCC || Op == 0xF4 || Op == 0xF5 || Op == 0xF8 || Op == 0xF9 ||
        Op == 0xFA || Op == 0xFB || Op == 0xFC || Op == 0xFD || (Op >= 0xA4 && Op <= 0xA7) ||
        (Op >= 0xAA && Op <= 0xAF)) {
        Out.Len = I;
        Out.Valid = true;
        return Out;
    }
    if (Op == 0xC3 || Op == 0xCB) {
        Out.Terminator = true;
        Out.Len = I;
        Out.Valid = true;
        return Out;
    }
    if (Op == 0xC2 || Op == 0xCA) {
        if (I + 2 > MaxLen) return Out;
        Out.Terminator = true;
        Out.Len = I + 2;
        Out.Valid = true;
        return Out;
    }
    if (Op == 0xE8 || Op == 0xE9) {
        if (I + 4 > MaxLen) return Out;
        Out.Kind = RelocKind::Rel32;
        Out.Terminator = (Op == 0xE9);
        Out.DispOffset = I;
        Out.Len = I + 4;
        Out.Valid = true;
        return Out;
    }
    if (Op == 0xEB) {
        if (I + 1 > MaxLen) return Out;
        Out.Kind = RelocKind::Rel8Jmp;
        Out.Terminator = true;
        Out.DispOffset = I;
        Out.Len = I + 1;
        Out.Valid = true;
        return Out;
    }
    if (Op >= 0x70 && Op <= 0x7F) {
        if (I + 1 > MaxLen) return Out;
        Out.Kind = RelocKind::Rel8Jcc;
        Out.DispOffset = I;
        Out.JccCc = Op & 0x0Fu;
        Out.Len = I + 1;
        Out.Valid = true;
        return Out;
    }
    if (Op >= 0xE0 && Op <= 0xE3) return Out;
    if (Op >= 0xB0 && Op <= 0xB7) {
        if (I + 1 > MaxLen) return Out;
        Out.Len = I + 1;
        Out.Valid = true;
        return Out;
    }
    if (Op >= 0xB8 && Op <= 0xBF) {
        const size_t Imm = RexW ? 8u : (Has66 ? 2u : 4u);
        if (I + Imm > MaxLen) return Out;
        Out.Len = I + Imm;
        Out.Valid = true;
        return Out;
    }
    if (Op >= 0xA0 && Op <= 0xA3) {
        const size_t Moffs = Has67 ? 4u : 8u;
        if (I + Moffs > MaxLen) return Out;
        Out.Len = I + Moffs;
        Out.Valid = true;
        return Out;
    }
    if (Op == 0x6A || Op == 0xA8 || Op == 0xCD || (Op >= 0xE4 && Op <= 0xE7) || (Op & 0xC7u) == 0x04u) {
        if (I + 1 > MaxLen) return Out;
        Out.Len = I + 1;
        Out.Valid = true;
        return Out;
    }
    if (Op == 0x68 || Op == 0xA9 || (Op & 0xC7u) == 0x05u) {
        const size_t Imm = Has66 ? 2u : 4u;
        if (I + Imm > MaxLen) return Out;
        Out.Len = I + Imm;
        Out.Valid = true;
        return Out;
    }
    if (Op == 0xC8) {
        if (I + 3 > MaxLen) return Out;
        Out.Len = I + 3;
        Out.Valid = true;
        return Out;
    }
    if (Op == 0xF6 || Op == 0xF7) {
        if (I >= MaxLen) return Out;
        const uint8_t Reg = (P[I] >> 3) & 7u;
        const size_t Imm = (Reg <= 1u) ? (Op == 0xF6 ? 1u : (Has66 ? 2u : 4u)) : 0u;
        DecodeModrm(Imm);
        return Out;
    }
    if (Op == 0x6B || Op == 0x80 || Op == 0x82 || Op == 0x83 || Op == 0xC0 || Op == 0xC1 || Op == 0xC6) {
        DecodeModrm(1u);
        return Out;
    }
    if (Op == 0x69 || Op == 0x81 || Op == 0xC7) {
        DecodeModrm(Has66 ? 2u : 4u);
        return Out;
    }
    if (Op == 0xFF && I < MaxLen && ((P[I] >> 3) & 7u) == 4u) {
        if (!DecodeModrm(0u)) return Out;
        Out.Terminator = true;
        return Out;
    }
    DecodeModrm(0u);
    return Out;
}

} // namespace SplatPortEngine::Runtime::Mods::TrampolineDetail
