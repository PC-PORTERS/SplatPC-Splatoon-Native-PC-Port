#pragma once

#include "Utils.hpp"

#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <string_view>
#include <type_traits>

namespace SplatPortEngine::Utils {

// 64-bit FNV-1a parameters and Knuth/MurmurHash3 mixing constants used across shader/cache keys.
inline constexpr uint64_t Fnv1a64Basis = 0xCBF29CE484222325ull;
inline constexpr uint64_t Fnv1a64Prime = 0x100000001B3ull;
inline constexpr uint64_t GoldenRatio64 = 0x9E3779B97F4A7C15ull;

// Standard xxHash64 primes and seed=0 initial lane values (v1..v4 = +p1+p2, +p2, 0, -p1).
inline constexpr uint64_t XxHash64Prime1 = 0x9E3779B185EBCA87ull;
inline constexpr uint64_t XxHash64Prime2 = 0xC2B2AE3D27D4EB4Full;
inline constexpr uint64_t XxHash64Prime3 = 0x165667B19E3779F9ull;
inline constexpr uint64_t XxHash64InitLane0 = 0x60EA27EEADC0B5D6ull;
inline constexpr uint64_t XxHash64InitLane3 = 0x61C8864E7A143579ull;

// MurmurHash3 fmix64 finalizer: spreads bit changes across all 64 output bits.
constexpr uint64_t Avalanche64(uint64_t Value) {
    Value ^= Value >> 33;
    Value *= 0xFF51AFD7ED558CCDull;
    Value ^= Value >> 33;
    Value *= 0xC4CEB9FE1A85EC53ull;
    return Value ^ (Value >> 33);
}

inline uint16_t ReadBe16(const uint8_t* Ptr) {
    return (uint16_t(Ptr[0]) << 8) | Ptr[1];
}

inline uint16_t ReadBe16(std::span<const uint8_t> Bytes, size_t Offset) {
    return ReadBe16(Bytes.data() + Offset);
}

inline uint16_t ReadLe16(const uint8_t* Ptr) {
    return static_cast<uint16_t>((uint16_t(Ptr[1]) << 8) | Ptr[0]);
}

inline uint16_t ReadLe16(std::span<const uint8_t> Bytes, size_t Offset) {
    return ReadLe16(Bytes.data() + Offset);
}

inline uint32_t ReadBe32(const uint8_t* Ptr) {
    return (uint32_t(Ptr[0]) << 24) | (uint32_t(Ptr[1]) << 16) | (uint32_t(Ptr[2]) << 8) | Ptr[3];
}

inline uint32_t ReadBe32(std::span<const uint8_t> Bytes, size_t Offset) {
    return ReadBe32(Bytes.data() + Offset);
}

inline uint64_t ReadBe64(const uint8_t* Ptr) {
    return (uint64_t(ReadBe32(Ptr)) << 32) | ReadBe32(Ptr + 4u);
}

inline uint64_t ReadBe64(std::span<const uint8_t> Bytes, size_t Offset) {
    return ReadBe64(Bytes.data() + Offset);
}

inline uint32_t ReadLe32(const uint8_t* Ptr) {
    uint32_t Word = 0u;
    std::memcpy(&Word, Ptr, sizeof(Word));
    return Word;
}

inline uint32_t ReadLe32(std::span<const uint8_t> Bytes, size_t Offset) {
    return ReadLe32(Bytes.data() + Offset);
}

inline uint32_t ReadLe32(const uint8_t* Base, uint64_t Offset) {
    return ReadLe32(Base + Offset);
}

inline float ReadBeFloat(const uint8_t* Ptr) {
    const uint32_t Raw = ReadBe32(Ptr);
    float Out = 0.0f;
    std::memcpy(&Out, &Raw, sizeof(Out));
    return Out;
}

inline void WriteBe16(uint8_t* Ptr, uint16_t Value) {
    Ptr[0] = static_cast<uint8_t>(Value >> 8);
    Ptr[1] = static_cast<uint8_t>(Value);
}

inline void WriteBe16(std::span<uint8_t> Bytes, size_t Offset, uint16_t Value) {
    WriteBe16(Bytes.data() + Offset, Value);
}

inline void WriteLe16(uint8_t* Ptr, uint16_t Value) {
    Ptr[0] = static_cast<uint8_t>(Value);
    Ptr[1] = static_cast<uint8_t>(Value >> 8);
}

inline void WriteLe16(std::span<uint8_t> Bytes, size_t Offset, uint16_t Value) {
    WriteLe16(Bytes.data() + Offset, Value);
}

inline void WriteBe32(uint8_t* Ptr, uint32_t Value) {
    for (unsigned I = 0u; I < 4u; ++I) Ptr[I] = static_cast<uint8_t>(Value >> (24u - I * 8u));
}

inline void WriteBe32(std::span<uint8_t> Bytes, size_t Offset, uint32_t Value) {
    WriteBe32(Bytes.data() + Offset, Value);
}

inline void WriteLe32(uint8_t* Ptr, uint32_t Value) {
    std::memcpy(Ptr, &Value, sizeof(Value));
}

inline void WriteLe32(std::span<uint8_t> Bytes, size_t Offset, uint32_t Value) {
    WriteLe32(Bytes.data() + Offset, Value);
}

inline void WriteBe64(uint8_t* Ptr, uint64_t Value) {
    WriteBe32(Ptr, static_cast<uint32_t>(Value >> 32));
    WriteBe32(Ptr + 4u, static_cast<uint32_t>(Value));
}

inline void WriteBe64(std::span<uint8_t> Bytes, size_t Offset, uint64_t Value) {
    WriteBe64(Bytes.data() + Offset, Value);
}

inline void WriteLe64(uint8_t* Ptr, uint64_t Value) {
    std::memcpy(Ptr, &Value, sizeof(Value));
}

inline void WriteLe64(std::span<uint8_t> Bytes, size_t Offset, uint64_t Value) {
    WriteLe64(Bytes.data() + Offset, Value);
}

inline void WriteBeFloat(uint8_t* Ptr, float Value) {
    uint32_t Bits = 0u;
    std::memcpy(&Bits, &Value, sizeof(Bits));
    WriteBe32(Ptr, Bits);
}

inline void WriteBeFloat(std::span<uint8_t> Bytes, size_t Offset, float Value) {
    WriteBeFloat(Bytes.data() + Offset, Value);
}

inline void WriteLeFloat(uint8_t* Ptr, float Value) {
    uint32_t Bits = 0u;
    std::memcpy(&Bits, &Value, sizeof(Bits));
    WriteLe32(Ptr, Bits);
}

inline void WriteLeFloat(std::span<uint8_t> Bytes, size_t Offset, float Value) {
    WriteLeFloat(Bytes.data() + Offset, Value);
}

template <typename T>
    requires std::is_integral_v<T>
[[nodiscard]] constexpr T ByteSwap(T Value) noexcept {
    if constexpr (sizeof(T) == 1)
        return Value;
    else if constexpr (sizeof(T) == 2)
        return static_cast<T>(ByteSwap16(static_cast<uint16_t>(Value)));
    else if constexpr (sizeof(T) == 4)
        return static_cast<T>(ByteSwap32(static_cast<uint32_t>(Value)));
    else if constexpr (sizeof(T) == 8)
        return static_cast<T>(ByteSwap64(static_cast<uint64_t>(Value)));
    else
        static_assert(sizeof(T) <= 8, "Unsupported integer width");
}

template <typename T>
    requires std::is_integral_v<T>
[[nodiscard]] constexpr T FromBe(T Value) noexcept {
    if constexpr (std::endian::native == std::endian::big) return Value;
    return ByteSwap(Value);
}

template <typename T>
    requires std::is_integral_v<T>
[[nodiscard]] constexpr T ToBe(T Value) noexcept {
    return FromBe(Value);
}

[[nodiscard]] constexpr int32_t SignExtend(uint32_t Val, int Bits) noexcept {
    const uint32_t Mask = 1u << (Bits - 1);
    return static_cast<int32_t>((Val ^ Mask) - Mask);
}

[[nodiscard]] constexpr uint64_t HashCombine64(uint64_t Seed, uint64_t Value) noexcept {
    return Seed ^ (Value + GoldenRatio64 + (Seed << 6) + (Seed >> 2));
}

inline uint64_t Fnv1a64Inline(const void* Data, size_t Size) {
    uint64_t Hash = Fnv1a64Basis;
    const auto* Ptr = static_cast<const uint8_t*>(Data);
    for (size_t Index = 0; Index < Size; ++Index) {
        Hash ^= Ptr[Index];
        Hash *= Fnv1a64Prime;
    }
    return Hash;
}

constexpr uint32_t Crc32Step(uint32_t Crc, uint8_t Byte) {
    Crc ^= Byte;
    for (unsigned Bit = 0u; Bit < 8u; ++Bit) Crc = (Crc >> 1) ^ (0xEDB88320u & (0u - (Crc & 1u)));
    return Crc;
}

constexpr uint32_t Crc32(std::span<const uint8_t> Bytes) {
    uint32_t Crc = 0xFFFFFFFFu;
    for (uint8_t Byte : Bytes) Crc = Crc32Step(Crc, Byte);
    return ~Crc;
}

constexpr uint32_t Crc32(std::string_view Text) {
    uint32_t Crc = 0xFFFFFFFFu;
    for (char Ch : Text) Crc = Crc32Step(Crc, static_cast<uint8_t>(Ch));
    return ~Crc;
}

constexpr uint16_t Crc16Ccitt(std::span<const uint8_t> Bytes) {
    uint16_t Crc = 0u;
    for (uint8_t Byte : Bytes) {
        for (int Bit = 0; Bit < 8; ++Bit) {
            Crc = (Crc & 0x8000u) ? static_cast<uint16_t>((Crc << 1) ^ 0x1021u) : static_cast<uint16_t>(Crc << 1);
        }
        Crc ^= Byte;
    }
    return Crc;
}

inline std::string ReadCstr(std::span<const uint8_t> Buf, size_t Offset) {
    if (Offset >= Buf.size()) return {};
    size_t End = Offset;
    while (End < Buf.size() && Buf[End] != 0u) ++End;
    return std::string(reinterpret_cast<const char*>(Buf.data() + Offset), End - Offset);
}

inline size_t ResolveRel(std::span<const uint8_t> Buf, size_t FieldOffset) {
    if (FieldOffset + 4u > Buf.size()) return 0u;
    const int32_t Delta = static_cast<int32_t>(ReadBe32(Buf.data() + FieldOffset));
    if (Delta == 0) return 0u;
    const int64_t Target = int64_t(FieldOffset) + int64_t(Delta);
    if (Target < 0 || size_t(Target) >= Buf.size()) return 0u;
    return size_t(Target);
}

} // namespace SplatPortEngine::Utils
