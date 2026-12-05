#pragma once

#include <cstdint>

namespace SplatPortEngine::Recompiler::Ppc {

// PPC bit numbering is big-endian: bit 0 is MSB, bit 31 is LSB.
[[nodiscard]] constexpr uint32_t Field(uint32_t Word, int Hi, int Lo) noexcept {
    const int Shift = 31 - Lo;
    const int Width = Lo - Hi + 1;
    const uint32_t Mask = (Width >= 32) ? ~0u : ((1u << Width) - 1u);
    return (Word >> Shift) & Mask;
}

[[nodiscard]] constexpr uint32_t Bit(uint32_t Word, int BitIndex) noexcept {
    return (Word >> (31 - BitIndex)) & 1u;
}

[[nodiscard]] inline constexpr int32_t SignExtend(uint32_t Val, int Bits) noexcept {
    const uint32_t SignBit = 1u << (Bits - 1);
    return static_cast<int32_t>((Val ^ SignBit) - SignBit);
}

[[nodiscard]] inline constexpr int32_t SignExtend16(uint32_t Val) noexcept {
    return SignExtend(Val & 0xFFFFu, 16);
}
[[nodiscard]] inline constexpr int32_t SignExtend14(uint32_t Val) noexcept {
    return SignExtend(Val & 0x3FFFu, 14);
}
[[nodiscard]] inline constexpr int32_t SignExtend24(uint32_t Val) noexcept {
    return SignExtend(Val & 0xFFFFFFu, 24);
}

[[nodiscard]] constexpr uint32_t Opcd(uint32_t Instr) noexcept {
    return Field(Instr, 0, 5);
}
[[nodiscard]] constexpr uint32_t Rt(uint32_t Instr) noexcept {
    return Field(Instr, 6, 10);
}
[[nodiscard]] constexpr uint32_t Rs(uint32_t Instr) noexcept {
    return Field(Instr, 6, 10);
}
[[nodiscard]] constexpr uint32_t Ra(uint32_t Instr) noexcept {
    return Field(Instr, 11, 15);
}
[[nodiscard]] constexpr uint32_t Rb(uint32_t Instr) noexcept {
    return Field(Instr, 16, 20);
}
[[nodiscard]] constexpr uint32_t RcReg(uint32_t Instr) noexcept {
    return Field(Instr, 21, 25);
}

[[nodiscard]] constexpr uint32_t Frt(uint32_t Instr) noexcept {
    return Field(Instr, 6, 10);
}
[[nodiscard]] constexpr uint32_t Frs(uint32_t Instr) noexcept {
    return Field(Instr, 6, 10);
}
[[nodiscard]] constexpr uint32_t Fra(uint32_t Instr) noexcept {
    return Field(Instr, 11, 15);
}
[[nodiscard]] constexpr uint32_t Frb(uint32_t Instr) noexcept {
    return Field(Instr, 16, 20);
}
[[nodiscard]] constexpr uint32_t Frc(uint32_t Instr) noexcept {
    return Field(Instr, 21, 25);
}

[[nodiscard]] constexpr uint32_t Bo(uint32_t Instr) noexcept {
    return Field(Instr, 6, 10);
}
[[nodiscard]] constexpr uint32_t Bi(uint32_t Instr) noexcept {
    return Field(Instr, 11, 15);
}

[[nodiscard]] inline int32_t Bd(uint32_t Instr) noexcept {
    return SignExtend14(Field(Instr, 16, 29)) << 2;
}
[[nodiscard]] inline int32_t Li(uint32_t Instr) noexcept {
    return SignExtend24(Field(Instr, 6, 29)) << 2;
}

[[nodiscard]] constexpr uint32_t Aa(uint32_t Instr) noexcept {
    return Bit(Instr, 30);
}
[[nodiscard]] constexpr uint32_t Lk(uint32_t Instr) noexcept {
    return Bit(Instr, 31);
}

[[nodiscard]] inline int32_t D(uint32_t Instr) noexcept {
    return SignExtend16(Field(Instr, 16, 31));
}
[[nodiscard]] inline int32_t Si(uint32_t Instr) noexcept {
    return D(Instr);
}
[[nodiscard]] constexpr uint32_t Ui(uint32_t Instr) noexcept {
    return Field(Instr, 16, 31);
}

[[nodiscard]] constexpr uint32_t XoX(uint32_t Instr) noexcept {
    return Field(Instr, 21, 30);
}
[[nodiscard]] constexpr uint32_t XoXl(uint32_t Instr) noexcept {
    return Field(Instr, 21, 30);
}
[[nodiscard]] constexpr uint32_t XoXfx(uint32_t Instr) noexcept {
    return Field(Instr, 21, 30);
}
[[nodiscard]] constexpr uint32_t XoA(uint32_t Instr) noexcept {
    return Field(Instr, 26, 30);
}
[[nodiscard]] constexpr uint32_t Xo(uint32_t Instr) noexcept {
    return XoX(Instr);
}

[[nodiscard]] constexpr uint32_t Sh(uint32_t Instr) noexcept {
    return Field(Instr, 16, 20);
}
[[nodiscard]] constexpr uint32_t Mb(uint32_t Instr) noexcept {
    return Field(Instr, 21, 25);
}
[[nodiscard]] constexpr uint32_t Me(uint32_t Instr) noexcept {
    return Field(Instr, 26, 30);
}

[[nodiscard]] constexpr uint32_t Crfd(uint32_t Instr) noexcept {
    return Field(Instr, 6, 8);
}
[[nodiscard]] constexpr uint32_t Crfs(uint32_t Instr) noexcept {
    return Field(Instr, 11, 13);
}
[[nodiscard]] constexpr uint32_t CrBt(uint32_t Instr) noexcept {
    return Field(Instr, 6, 10);
}
[[nodiscard]] constexpr uint32_t CrBa(uint32_t Instr) noexcept {
    return Field(Instr, 11, 15);
}
[[nodiscard]] constexpr uint32_t CrBb(uint32_t Instr) noexcept {
    return Field(Instr, 16, 20);
}
[[nodiscard]] constexpr uint32_t Fm(uint32_t Instr) noexcept {
    return Field(Instr, 7, 14);
}

// SPR encoding in mtspr/mfspr swaps the two 5-bit halves.
[[nodiscard]] constexpr uint32_t SprField(uint32_t Instr) noexcept {
    return (Field(Instr, 16, 20) << 5) | Field(Instr, 11, 15);
}

[[nodiscard]] constexpr uint32_t To(uint32_t Instr) noexcept {
    return Field(Instr, 6, 10);
}
[[nodiscard]] constexpr uint32_t Nb(uint32_t Instr) noexcept {
    return Field(Instr, 16, 20);
}
[[nodiscard]] constexpr uint32_t Oe(uint32_t Instr) noexcept {
    return Bit(Instr, 21);
}
[[nodiscard]] constexpr uint32_t Rc(uint32_t Instr) noexcept {
    return Bit(Instr, 31);
}

[[nodiscard]] constexpr uint32_t PsqW(uint32_t Instr) noexcept {
    return Bit(Instr, 15);
}
[[nodiscard]] constexpr uint32_t PsqI(uint32_t Instr) noexcept {
    return Field(Instr, 12, 14);
}
[[nodiscard]] constexpr uint32_t GqrIdx(uint32_t Instr) noexcept {
    return PsqI(Instr);
}
[[nodiscard]] inline int32_t PsqD(uint32_t Instr) noexcept {
    return SignExtend(Field(Instr, 20, 31), 12);
}

namespace Spr {

inline constexpr uint32_t Xer = 1;
inline constexpr uint32_t Lr = 8;
inline constexpr uint32_t Ctr = 9;
inline constexpr uint32_t Dsisr = 18;
inline constexpr uint32_t Dar = 19;
inline constexpr uint32_t Dec = 22;
inline constexpr uint32_t Sdr1 = 25;
inline constexpr uint32_t Srr0 = 26;
inline constexpr uint32_t Srr1 = 27;
inline constexpr uint32_t Tbl = 268;
inline constexpr uint32_t Tbu = 269;
inline constexpr uint32_t Sprg0 = 272;
inline constexpr uint32_t Sprg1 = 273;
inline constexpr uint32_t Sprg2 = 274;
inline constexpr uint32_t Sprg3 = 275;
inline constexpr uint32_t Pvr = 287;
inline constexpr uint32_t Hid0 = 1008;
inline constexpr uint32_t Hid1 = 1009;
inline constexpr uint32_t Hid2 = 920;
inline constexpr uint32_t Wpar = 921;
inline constexpr uint32_t Dmau = 922;
inline constexpr uint32_t Dmal = 923;
inline constexpr uint32_t Gqr0 = 912;
inline constexpr uint32_t Gqr1 = 913;
inline constexpr uint32_t Gqr2 = 914;
inline constexpr uint32_t Gqr3 = 915;
inline constexpr uint32_t Gqr4 = 916;
inline constexpr uint32_t Gqr5 = 917;
inline constexpr uint32_t Gqr6 = 918;
inline constexpr uint32_t Gqr7 = 919;
inline constexpr uint32_t Upmc1 = 937;
inline constexpr uint32_t Upmc2 = 938;
inline constexpr uint32_t Usia = 939;
inline constexpr uint32_t Upmc3 = 941;
inline constexpr uint32_t Upmc4 = 942;
inline constexpr uint32_t L2cr = 1017;
inline constexpr uint32_t Ictc = 1019;
inline constexpr uint32_t Thrm1 = 1020;
inline constexpr uint32_t Thrm2 = 1021;
inline constexpr uint32_t Thrm3 = 1022;
inline constexpr uint32_t Pir = 1023;

[[nodiscard]] constexpr bool IsGqr(uint32_t SprNum) noexcept {
    return SprNum >= Gqr0 && SprNum <= Gqr7;
}
[[nodiscard]] constexpr uint32_t GqrIndex(uint32_t SprNum) noexcept {
    return SprNum - Gqr0;
}

} // namespace Spr

} // namespace SplatPortEngine::Recompiler::Ppc
