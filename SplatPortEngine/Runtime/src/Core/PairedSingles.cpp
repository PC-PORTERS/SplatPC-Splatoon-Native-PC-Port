#include "Core/PairedSingles.hpp"
#include "Core/MemoryAccess.hpp"
#include "Utils.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <type_traits>

namespace {

bool PairedInlineFromEnv() {
    const std::string V = SplatPortEngine::Utils::GetEnv("SPLATPORT_PAIRED_INLINE");
    return V.empty() || V[0] != '0';
}

} // namespace

extern "C" const bool SplatPairedInlineEnabled = PairedInlineFromEnv();

namespace SplatPortEngine::Runtime {

const bool PairedInlineEnabled = SplatPairedInlineEnabled;

namespace PsDetail {

uint32_t Bits(uint32_t W, unsigned First, unsigned Last);
[[noreturn]] void Undefined(uint32_t Word);
void ExecutePairedSingleOp(CPUState* Cpu, uint32_t W, uint32_t D, uint32_t A, uint32_t B, uint32_t C);

static float AsFloat(uint32_t V) {
    float F = 0.0f;
    std::memcpy(&F, &V, 4);
    return F;
}

enum class QuantType : uint32_t { QFloat = 0, QU8 = 4, QU16 = 5, QS8 = 6, QS16 = 7 };

template <class T> static double LoadQuantized(uint8_t* Mem, uint32_t Ea, double Factor) {
    if constexpr (std::is_same_v<T, float>)
        return double(AsFloat(Read32(Mem, Ea)));
    else if constexpr (sizeof(T) == 1)
        return double(T(Read8(Mem, Ea))) * Factor;
    else
        return double(T(Read16(Mem, Ea))) * Factor;
}

template <class T> static void LoadPair(CPUState* Cpu, uint32_t Frd, uint32_t Ea, uint32_t W, uint32_t Scale) {
    const double Factor =
        std::is_same_v<T, float> ? 1.0 : std::bit_cast<double>(uint64_t(1023 - PsqSignedScale(Scale)) << 52);
    Cpu->f[Frd] = LoadQuantized<T>(Cpu->mem, Ea, Factor);
    Cpu->ps1[Frd] = W ? 1.0 : LoadQuantized<T>(Cpu->mem, Ea + uint32_t(sizeof(T)), Factor);
}

template <typename T> static T Saturate(double V) {
    return T(std::max(double(std::numeric_limits<T>::min()), std::min(V, double(std::numeric_limits<T>::max()))));
}

template <class T> static void StoreQuantized(CPUState* Cpu, uint32_t Ea, double V, double Factor) {
    if constexpr (std::is_same_v<T, float>) {
        PsqStoreFloat(Cpu->mem, Ea, V);
    } else {
        const T Val = std::isnan(V) ? (std::signbit(V) ? std::numeric_limits<T>::min() : std::numeric_limits<T>::max())
                                    : Saturate<T>(V * Factor);
        if constexpr (sizeof(T) == 1)
            Write8(Cpu->mem, Ea, uint8_t(Val));
        else
            Write16(Cpu->mem, Ea, uint16_t(Val));
    }
}

template <class T> static void StorePair(CPUState* Cpu, uint32_t Frs, uint32_t Ea, uint32_t W, uint32_t Scale) {
    const double Factor =
        std::is_same_v<T, float> ? 1.0 : std::bit_cast<double>(uint64_t(1023 + PsqSignedScale(Scale)) << 52);
    StoreQuantized<T>(Cpu, Ea, Cpu->f[Frs], Factor);
    if (!W) StoreQuantized<T>(Cpu, Ea + uint32_t(sizeof(T)), Cpu->ps1[Frs], Factor);
}

static void PsqLoad(CPUState* Cpu, uint32_t Frd, uint32_t Ea, uint32_t W, uint32_t I) {
    const uint32_t G = Cpu->gqr[I], Scale = (G >> 24) & 0x3F;
    const QuantType Type = static_cast<QuantType>((G >> 16) & 7);
    switch (Type) {
    case QuantType::QFloat: LoadPair<float>(Cpu, Frd, Ea, W, Scale); break;
    case QuantType::QU8: LoadPair<uint8_t>(Cpu, Frd, Ea, W, Scale); break;
    case QuantType::QU16: LoadPair<uint16_t>(Cpu, Frd, Ea, W, Scale); break;
    case QuantType::QS8: LoadPair<int8_t>(Cpu, Frd, Ea, W, Scale); break;
    case QuantType::QS16: LoadPair<int16_t>(Cpu, Frd, Ea, W, Scale); break;
    default: throw std::runtime_error("psq load undefined quantization type");
    }
}

static void PsqStore(CPUState* Cpu, uint32_t Frs, uint32_t Ea, uint32_t W, uint32_t I) {
    const uint32_t G = Cpu->gqr[I], Scale = (G >> 8) & 0x3F;
    const QuantType Type = static_cast<QuantType>(G & 7);
    switch (Type) {
    case QuantType::QFloat: StorePair<float>(Cpu, Frs, Ea, W, Scale); break;
    case QuantType::QU8: StorePair<uint8_t>(Cpu, Frs, Ea, W, Scale); break;
    case QuantType::QU16: StorePair<uint16_t>(Cpu, Frs, Ea, W, Scale); break;
    case QuantType::QS8: StorePair<int8_t>(Cpu, Frs, Ea, W, Scale); break;
    case QuantType::QS16: StorePair<int16_t>(Cpu, Frs, Ea, W, Scale); break;
    default: throw std::runtime_error("psq store undefined quantization type");
    }
}

} // namespace PsDetail

void PsMem(CPUState* Cpu, uint8_t* Mem, uint32_t W) {
    (void)Mem;
    const uint32_t Op = W >> 26;
    const uint32_t D = PsDetail::Bits(W, 6, 10), A = PsDetail::Bits(W, 11, 15);
    const uint32_t B = PsDetail::Bits(W, 16, 20), C = PsDetail::Bits(W, 21, 25);
    auto Ra0 = [&]() { return A ? Cpu->r[A] : 0u; };

    if (Op == 56 || Op == 57 || Op == 60 || Op == 61) {
        const uint32_t WBit = PsDetail::Bits(W, 16, 16), I = PsDetail::Bits(W, 17, 19);
        const int32_t Disp = int32_t(PsDetail::Bits(W, 20, 31) << 20) >> 20;
        const bool Update = (Op == 57 || Op == 61);
        const uint32_t Ea = (Update ? Cpu->r[A] : Ra0()) + uint32_t(Disp);
        if (Op < 60)
            PsDetail::PsqLoad(Cpu, D, Ea, WBit, I);
        else
            PsDetail::PsqStore(Cpu, D, Ea, WBit, I);
        if (Update) Cpu->r[A] = Ea;
        return;
    }
    if (Op == 31) {
        const uint32_t Spr = PsDetail::Bits(W, 11, 15) | (PsDetail::Bits(W, 16, 20) << 5);
        const uint32_t Xo = PsDetail::Bits(W, 21, 30);
        const uint32_t Idx = (Spr >= 912 && Spr <= 919) ? (Spr - 912) : (Spr >= 896 && Spr <= 903) ? (Spr - 896) : 8u;
        if (Idx > 7u) PsDetail::Undefined(W);
        if (Xo == 467)
            Cpu->gqr[Idx] = Cpu->r[D];
        else if (Xo == 339)
            Cpu->r[D] = Cpu->gqr[Idx];
        else
            PsDetail::Undefined(W);
        return;
    }
    if (Op != 4) PsDetail::Undefined(W);

    const uint32_t Xo6 = PsDetail::Bits(W, 25, 30);
    if (Xo6 == 6 || Xo6 == 7 || Xo6 == 38 || Xo6 == 39) {
        const uint32_t WBit = PsDetail::Bits(W, 21, 21), I = PsDetail::Bits(W, 22, 24);
        const bool Update = Xo6 >= 38;
        const uint32_t Ea = (Update ? Cpu->r[A] : Ra0()) + Cpu->r[B];
        if ((Xo6 & 1u) == 0)
            PsDetail::PsqLoad(Cpu, D, Ea, WBit, I);
        else
            PsDetail::PsqStore(Cpu, D, Ea, WBit, I);
        if (Update) Cpu->r[A] = Ea;
        return;
    }
    PsDetail::ExecutePairedSingleOp(Cpu, W, D, A, B, C);
}

void Ps(CPUState* Cpu, uint32_t Word) {
    PsMem(Cpu, Cpu->mem, Word);
}

void Trap(CPUState* Cpu, uint32_t W, uint32_t Pc) {
    const uint32_t To = PsDetail::Bits(W, 6, 10), A = Cpu->r[PsDetail::Bits(W, 11, 15)];
    const uint32_t B = (W >> 26) == 3 ? uint32_t(int32_t(int16_t(W & 0xFFFFu))) : Cpu->r[PsDetail::Bits(W, 16, 20)];
    const bool Hit = ((To & 16u) && int32_t(A) < int32_t(B)) || ((To & 8u) && int32_t(A) > int32_t(B)) ||
                     ((To & 4u) && A == B) || ((To & 2u) && A < B) || ((To & 1u) && A > B);
    if (!Hit) return;
    char Text[96];
    std::snprintf(Text, sizeof(Text), "guest trap %08X at %08X (lr=%08X)", W, Pc, Cpu->lr);
    Utils::TraceLog(Utils::LogLevel::Error, "trap", "%s", Text);
    throw std::runtime_error(Text);
}

} // namespace SplatPortEngine::Runtime

extern "C" {

void SplatPsMem(CPUState* Cpu, uint8_t* Mem, uint32_t Word) noexcept(false) {
    SplatPortEngine::Runtime::PsMem(Cpu, Mem, Word);
}

void SplatTrap(CPUState* Cpu, uint32_t Word, uint32_t Pc) noexcept(false) {
    SplatPortEngine::Runtime::Trap(Cpu, Word, Pc);
}

} // extern "C"
