#include "Core/PairedSingles.hpp"
#include "Core/MemoryAccess.hpp"

#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <stdexcept>

namespace SplatPortEngine::Runtime::PsDetail {

uint32_t Bits(uint32_t W, unsigned First, unsigned Last) {
    return (W >> (31u - Last)) & ((1u << (Last - First + 1u)) - 1u);
}

static float AsFloat(uint32_t V) {
    float F = 0.0f;
    std::memcpy(&F, &V, 4);
    return F;
}

static uint32_t AsBits(float F) {
    uint32_t V = 0;
    std::memcpy(&V, &F, 4);
    return V;
}

static double RoundSingle(double V) {
    return double(FlushDenormal(float(V)));
}
static double CopySingle(double V) {
    return double(float(V));
}

static float TruncateSingle(double V) {
    if (std::isnan(V) || std::isinf(V)) return float(V);
    float F = float(V);
    if (std::isinf(F) || std::fabs(double(F)) > std::fabs(V)) F = std::nextafter(F, 0.0f);
    return F;
}

static void SetPair(CPUState* Cpu, uint32_t D, double P0, double P1) {
    Cpu->f[D] = P0;
    Cpu->ps1[D] = P1;
}

static void RecordCr1(CPUState* Cpu, uint32_t W) {
    if (W & 1u) Cpu->cr[1] = (Cpu->fpscr >> 28) & 0xFu;
}

static void Compare(CPUState* Cpu, uint32_t Crf, double A, double B) {
    const uint32_t C = CmpF64(A, B);
    Cpu->cr[Crf] = C;
    Cpu->fpscr = (Cpu->fpscr & ~0xF000u) | (C << 12);
}

[[noreturn]] void Undefined(uint32_t Word) {
    char Text[96];
    std::snprintf(Text, sizeof(Text), "paired-single instruction %08X not implemented", Word);
    throw std::runtime_error(Text);
}

void ExecutePairedSingleOp(CPUState* Cpu, uint32_t W, uint32_t D, uint32_t A, uint32_t B, uint32_t C) {
    const uint32_t Xo5 = Bits(W, 26, 30);
    const uint32_t Xo10 = Bits(W, 21, 30);
    const double A0 = Cpu->f[A], A1 = Cpu->ps1[A];
    const double B0 = Cpu->f[B], B1 = Cpu->ps1[B];
    const double C0 = Cpu->f[C], C1 = Cpu->ps1[C];

    switch (Xo5) {
    case 10:
        SetPair(Cpu, D, RoundSingle(A0 + B1), CopySingle(C1));
        RecordCr1(Cpu, W);
        return;
    case 11:
        SetPair(Cpu, D, CopySingle(C0), RoundSingle(A0 + B1));
        RecordCr1(Cpu, W);
        return;
    case 12:
        SetPair(Cpu, D, RoundSingle(A0 * C0), RoundSingle(A1 * C0));
        RecordCr1(Cpu, W);
        return;
    case 13:
        SetPair(Cpu, D, RoundSingle(A0 * C1), RoundSingle(A1 * C1));
        RecordCr1(Cpu, W);
        return;
    case 14:
        SetPair(Cpu, D, RoundSingle(std::fma(A0, C0, B0)), RoundSingle(std::fma(A1, C0, B1)));
        RecordCr1(Cpu, W);
        return;
    case 15:
        SetPair(Cpu, D, RoundSingle(std::fma(A0, C1, B0)), RoundSingle(std::fma(A1, C1, B1)));
        RecordCr1(Cpu, W);
        return;
    case 18:
        SetPair(Cpu, D, RoundSingle(A0 / B0), RoundSingle(A1 / B1));
        RecordCr1(Cpu, W);
        return;
    case 20:
        SetPair(Cpu, D, RoundSingle(A0 - B0), RoundSingle(A1 - B1));
        RecordCr1(Cpu, W);
        return;
    case 21:
        SetPair(Cpu, D, RoundSingle(A0 + B0), RoundSingle(A1 + B1));
        RecordCr1(Cpu, W);
        return;
    case 23:
        SetPair(Cpu, D, A0 >= 0.0 ? C0 : B0, A1 >= 0.0 ? C1 : B1);
        RecordCr1(Cpu, W);
        return;
    case 24:
        SetPair(Cpu, D, RoundSingle(1.0 / B0), RoundSingle(1.0 / B1));
        RecordCr1(Cpu, W);
        return;
    case 25:
        SetPair(Cpu, D, RoundSingle(A0 * C0), RoundSingle(A1 * C1));
        RecordCr1(Cpu, W);
        return;
    case 26:
        SetPair(Cpu, D, RoundSingle(1.0 / std::sqrt(B0)), RoundSingle(1.0 / std::sqrt(B1)));
        RecordCr1(Cpu, W);
        return;
    case 28:
        SetPair(Cpu, D, RoundSingle(std::fma(A0, C0, -B0)), RoundSingle(std::fma(A1, C1, -B1)));
        RecordCr1(Cpu, W);
        return;
    case 29:
        SetPair(Cpu, D, RoundSingle(std::fma(A0, C0, B0)), RoundSingle(std::fma(A1, C1, B1)));
        RecordCr1(Cpu, W);
        return;
    case 30:
        SetPair(Cpu, D, -RoundSingle(std::fma(A0, C0, -B0)), -RoundSingle(std::fma(A1, C1, -B1)));
        RecordCr1(Cpu, W);
        return;
    case 31:
        SetPair(Cpu, D, -RoundSingle(std::fma(A0, C0, B0)), -RoundSingle(std::fma(A1, C1, B1)));
        RecordCr1(Cpu, W);
        return;
    default: break;
    }

    auto Move = [&](uint32_t Mode) {
        uint32_t P0 = AsBits(float(B0)), P1 = AsBits(TruncateSingle(B1));
        if (Mode == 1) {
            P0 ^= 0x80000000u;
            P1 ^= 0x80000000u;
        } else if (Mode == 2) {
            P0 &= 0x7FFFFFFFu;
            P1 &= 0x7FFFFFFFu;
        } else if (Mode == 3) {
            P0 |= 0x80000000u;
            P1 |= 0x80000000u;
        }
        SetPair(Cpu, D, AsFloat(P0), AsFloat(P1));
        RecordCr1(Cpu, W);
    };
    auto Merge = [&](double First, double Second) {
        uint64_t Sb = 0;
        std::memcpy(&Sb, &Second, 8);
        const uint32_t Exp = uint32_t(Sb >> 52) & 0x7FFu;
        const float S = (Exp >= 1151u && Exp < 2047u) ? FLT_MAX : TruncateSingle(Second);
        SetPair(Cpu, D, double(float(First)), double(S));
        RecordCr1(Cpu, W);
    };

    const uint32_t Crf = Bits(W, 6, 8);
    switch (Xo10) {
    case 0:
    case 32: Compare(Cpu, Crf, A0, B0); return;
    case 64:
    case 96: Compare(Cpu, Crf, A1, B1); return;
    case 72: Move(0); return;
    case 40: Move(1); return;
    case 264: Move(2); return;
    case 136: Move(3); return;
    case 528: Merge(A0, B0); return;
    case 560: Merge(A0, B1); return;
    case 592: Merge(A1, B0); return;
    case 624: Merge(A1, B1); return;
    default: Undefined(W);
    }
}

} // namespace SplatPortEngine::Runtime::PsDetail
