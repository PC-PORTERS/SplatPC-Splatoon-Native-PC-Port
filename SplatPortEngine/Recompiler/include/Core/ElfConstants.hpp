#pragma once

#include <bit>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace SplatPortEngine::Recompiler::Core::Elf {

using Elf32Addr = uint32_t;
using Elf32Off = uint32_t;
using Elf32Half = uint16_t;
using Elf32Word = uint32_t;
using Elf32Sword = int32_t;
using Elf32Byte = uint8_t;

inline constexpr size_t EiNident = 16;
inline constexpr size_t EiMag0 = 0;
inline constexpr size_t EiMag1 = 1;
inline constexpr size_t EiMag2 = 2;
inline constexpr size_t EiMag3 = 3;
inline constexpr size_t EiClass = 4;
inline constexpr size_t EiData = 5;

inline constexpr uint8_t ElfMag0 = 0x7Fu;
inline constexpr uint8_t ElfMag1 = 'E';
inline constexpr uint8_t ElfMag2 = 'L';
inline constexpr uint8_t ElfMag3 = 'F';
inline constexpr uint8_t ElfClass32 = 1u;
inline constexpr uint8_t ElfData2Msb = 2u;

inline constexpr Elf32Half EmPpc = 20u;
inline constexpr Elf32Half ShnUndef = 0u;

inline constexpr Elf32Word ShtNull = 0u;
inline constexpr Elf32Word ShtSymtab = 2u;
inline constexpr Elf32Word ShtStrtab = 3u;
inline constexpr Elf32Word ShtRela = 4u;
inline constexpr Elf32Word ShtNobits = 8u;
inline constexpr Elf32Word ShtRplExports = 0x80000001u;
inline constexpr Elf32Word ShtRplImports = 0x80000002u;
inline constexpr Elf32Word ShtRplCrcs = 0x80000003u;
inline constexpr Elf32Word ShtRplFileInfo = 0x80000004u;

inline constexpr Elf32Word ShfWrite = 0x00000001u;
inline constexpr Elf32Word ShfAlloc = 0x00000002u;
inline constexpr Elf32Word ShfExecInstr = 0x00000004u;
inline constexpr Elf32Word ShfRplZlib = 0x08000000u;

inline constexpr uint8_t StbLocal = 0u;
inline constexpr uint8_t StbGlobal = 1u;
inline constexpr uint8_t StbWeak = 2u;

inline constexpr uint8_t SttNoType = 0u;
inline constexpr uint8_t SttObject = 1u;
inline constexpr uint8_t SttFunc = 2u;
inline constexpr uint8_t SttSection = 3u;

inline constexpr uint32_t RplFlagIsRpx = 0x00000002u;
inline constexpr uint32_t RplFlagHasTls = 0x00000010u;
inline constexpr uint32_t RplFlagUsedSda = 0x00000020u;

// PowerPC ELF relocation types.
inline constexpr uint32_t RPpcNone = 0u;
inline constexpr uint32_t RPpcAddr32 = 1u;
inline constexpr uint32_t RPpcAddr24 = 2u;
inline constexpr uint32_t RPpcAddr16 = 3u;
inline constexpr uint32_t RPpcAddr16Lo = 4u;
inline constexpr uint32_t RPpcAddr16Hi = 5u;
inline constexpr uint32_t RPpcAddr16Ha = 6u;
inline constexpr uint32_t RPpcRel24 = 10u;
inline constexpr uint32_t RPpcRel14 = 11u;
inline constexpr uint32_t RPpcRel32 = 26u;
inline constexpr uint32_t RPpcRelative = 22u;
inline constexpr uint32_t RPpcJmpSlot = 21u;
inline constexpr uint32_t RPpcGlobDat = 20u;
inline constexpr uint32_t RPpcEmbSda21 = 109u;
inline constexpr uint32_t RPpcEmbRelsda = 116u;

[[nodiscard]] constexpr uint8_t Elf32StBind(uint8_t Info) noexcept {
    return static_cast<uint8_t>(Info >> 4);
}
[[nodiscard]] constexpr uint8_t Elf32StType(uint8_t Info) noexcept {
    return static_cast<uint8_t>(Info & 0x0Fu);
}
[[nodiscard]] constexpr Elf32Word Elf32RSym(Elf32Word Info) noexcept {
    return Info >> 8;
}
[[nodiscard]] constexpr Elf32Word Elf32RType(Elf32Word Info) noexcept {
    return Info & 0xFFu;
}

namespace Detail {

template <typename T>
    requires std::is_integral_v<T>
[[nodiscard]] constexpr T SwapBytes(T Value) noexcept {
    if constexpr (sizeof(T) == 1) {
        return Value;
    } else if constexpr (sizeof(T) == 2) {
        auto V = static_cast<uint16_t>(Value);
        return static_cast<T>(static_cast<uint16_t>((V >> 8) | (V << 8)));
    } else if constexpr (sizeof(T) == 4) {
        auto V = static_cast<uint32_t>(Value);
        return static_cast<T>(((V & 0xFF000000u) >> 24) | ((V & 0x00FF0000u) >> 8) | ((V & 0x0000FF00u) << 8) |
                              ((V & 0x000000FFu) << 24));
    } else {
        auto V = static_cast<uint64_t>(Value);
        return static_cast<T>(((V & 0xFF00000000000000ull) >> 56) | ((V & 0x00FF000000000000ull) >> 40) |
                              ((V & 0x0000FF0000000000ull) >> 24) | ((V & 0x000000FF00000000ull) >> 8) |
                              ((V & 0x00000000FF000000ull) << 8) | ((V & 0x0000000000FF0000ull) << 24) |
                              ((V & 0x000000000000FF00ull) << 40) | ((V & 0x00000000000000FFull) << 56));
    }
}

} // namespace Detail

template <typename T>
    requires std::is_integral_v<T>
[[nodiscard]] constexpr T FromBe(T Value) noexcept {
    if constexpr (std::endian::native == std::endian::big) {
        return Value;
    } else {
        return Detail::SwapBytes(Value);
    }
}

template <typename T>
    requires std::is_integral_v<T>
[[nodiscard]] constexpr T ToBe(T Value) noexcept {
    return FromBe(Value);
}

} // namespace SplatPortEngine::Recompiler::Core::Elf
