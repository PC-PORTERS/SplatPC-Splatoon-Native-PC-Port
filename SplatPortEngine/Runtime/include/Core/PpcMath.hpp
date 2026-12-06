#pragma once

#include "Core/RuntimeC.h"

#include <cstdint>

namespace SplatPortEngine::Runtime {

inline uint32_t DivW(uint32_t A, uint32_t B) {
    return SplatDivW(A, B);
}
inline uint32_t DivWu(uint32_t A, uint32_t B) {
    return SplatDivWu(A, B);
}
inline uint32_t Abs32(uint32_t V) {
    return SplatAbs32(V);
}
inline uint32_t Rotl32(uint32_t V, uint32_t N) {
    return SplatRotl32(V, N);
}
inline uint32_t Rotr32(uint32_t V, uint32_t N) {
    return SplatRotr32(V, N);
}
inline uint32_t Clz32(uint32_t V) {
    return SplatClz32(V);
}
inline uint32_t Clo32(uint32_t V) {
    return SplatClo32(V);
}
inline uint32_t PopCount32(uint32_t V) {
    return SplatPopCount32(V);
}
inline uint32_t Rlwinm(uint32_t V, uint32_t Sh, uint32_t Mb, uint32_t Me) {
    return SplatRlwinm(V, Sh, Mb, Me);
}
inline uint32_t AddCi32(uint32_t A, uint32_t B, uint32_t Cin) {
    return SplatAddCi32(A, B, Cin);
}
inline uint32_t CarryOut32(uint32_t A, uint32_t B, uint32_t Cin) {
    return SplatCarryOut32(A, B, Cin);
}
inline uint32_t SrawResult(uint32_t V, uint32_t Amount) {
    return SplatSrawResult(V, Amount);
}
inline uint32_t SrawCarry(uint32_t V, uint32_t Amount) {
    return SplatSrawCarry(V, Amount);
}
inline uint32_t CmpS32(uint32_t A, uint32_t B) {
    return SplatCmpS32(A, B);
}
inline uint32_t CmpU32(uint32_t A, uint32_t B) {
    return SplatCmpU32(A, B);
}
inline uint32_t CmpF64(double A, double B) {
    return SplatCmpF64(A, B);
}
inline float FlushDenormal(float F) {
    return SplatFlushDenormal(F);
}
inline double FRound(double V) {
    return SplatFRound(V);
}
inline uint32_t FprLowWord(double Value) {
    return SplatFprLowWord(Value);
}
inline void Fctiwz(CPUState* Cpu, double& Destination, double Source, bool Record) {
    SplatFctiwzPtr(Cpu, &Destination, Source, Record);
}
inline void InitThreadGqrs(CPUState* Cpu) {
    SplatInitThreadGqrs(Cpu);
}

} // namespace SplatPortEngine::Runtime
