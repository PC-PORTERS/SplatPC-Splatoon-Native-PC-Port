#pragma once

#include <array>
#include <bit>
#include <cstdint>

namespace SplatPortEngine::Renderer::Gx2 {

struct RegisterRange {
    uint16_t First{0};
    uint16_t Last{0};
};

inline constexpr RegisterRange TranslatorRegisters[] = {
    {0xA08Fu, 0xA08Fu}, {0xA0E0u, 0xA0FFu}, {0xA104u, 0xA104u}, {0xA185u, 0xA18Eu}, {0xA191u, 0xA1B6u},
    {0xA1E8u, 0xA1E8u}, {0xA203u, 0xA204u}, {0xA206u, 0xA207u}, {0xA214u, 0xA215u}, {0xA21Au, 0xA21Au},
    {0xA22Bu, 0xA22Bu}, {0xA232u, 0xA232u}, {0xA238u, 0xA238u}, {0xA29Bu, 0xA29Bu}, {0xA2A1u, 0xA2A1u},
    {0xA2ACu, 0xA2ACu}, {0xA2B5u, 0xA2B5u}, {0xA2B9u, 0xA2B9u}, {0xA2BDu, 0xA2BDu}, {0xA2C1u, 0xA2C1u},
    {0xA2C8u, 0xA2C8u}, {0x2256u, 0x2256u},
};

inline constexpr unsigned CountTranslatorRegisters() {
    unsigned Count = 0u;
    for (const auto& Range : TranslatorRegisters) Count += Range.Last - Range.First + 1u;
    return Count;
}

inline constexpr unsigned ExactKeyRegisterCount = CountTranslatorRegisters();
inline constexpr uint32_t CanonicalKeyTag = 0x43414E32u; // "CAN2"

inline constexpr unsigned ExactWordIndex(uint32_t Reg) {
    unsigned Index = 0u;
    for (const auto& Range : TranslatorRegisters) {
        if (Reg >= Range.First && Reg <= Range.Last) return Index + (Reg - Range.First);
        Index += Range.Last - Range.First + 1u;
    }
    return ~0u;
}

inline constexpr std::array<uint16_t, ExactKeyRegisterCount> ExactKeyRegisters = [] {
    std::array<uint16_t, ExactKeyRegisterCount> Regs{};
    unsigned Index = 0u;
    for (const auto& Range : TranslatorRegisters) {
        for (uint32_t Reg = Range.First; Reg <= Range.Last; ++Reg) Regs[Index++] = static_cast<uint16_t>(Reg);
    }
    return Regs;
}();

inline constexpr uint32_t TranslatorRegisterBits(uint32_t Reg) {
    switch (Reg) {
    case 0xA104u: return 0xFu;
    case 0xA204u: return 1u << 19;
    case 0xA206u: return 0x3Fu;
    case 0x2256u:
    case 0xA1B1u:
    case 0xA1B2u:
    case 0xA1B5u:
    case 0xA1B6u:
    case 0xA1E8u:
    case 0xA203u:
    case 0xA207u:
    case 0xA214u:
    case 0xA215u:
    case 0xA21Au:
    case 0xA22Bu:
    case 0xA232u:
    case 0xA238u:
    case 0xA29Bu:
    case 0xA2A1u:
    case 0xA2C8u: return 0u;
    default: return ~0u;
    }
}

inline constexpr uint32_t CanonicalRegisterValue(uint32_t Reg, uint32_t Value, bool StreamoutEnabled) {
    switch (Reg) {
    case 0xA104u: return (Value & 8u) ? (Value & 0xFu) : 0u;
    case 0xA2ACu: return StreamoutEnabled ? 1u : 0u;
    case 0xA2B5u:
    case 0xA2B9u:
    case 0xA2BDu:
    case 0xA2C1u: return StreamoutEnabled ? Value : 0u;
    default: return Value & TranslatorRegisterBits(Reg);
    }
}

inline constexpr uint32_t CanonicalTextureBits(uint32_t Bits) {
    return (Bits & 7u) | ((((Bits >> 3) & 3u) == 1u) ? 8u : 0u);
}

inline bool ApplySemanticClear(uint32_t* Regs, uint32_t ClearMask) {
    bool AnyChanged = false;
    while (ClearMask != 0u) {
        const unsigned Bit = static_cast<unsigned>(std::countr_zero(ClearMask));
        ClearMask &= ClearMask - 1u;
        if (Regs[0xA0E0u + Bit] != 0xFFu) {
            Regs[0xA0E0u + Bit] = 0xFFu;
            AnyChanged = true;
        }
    }
    return AnyChanged;
}

template <class HashFn, class AttrContainer, class DefaultEndianFn>
inline void HashCanonicalState(HashFn& Hash, const uint32_t* Words, const uint32_t* TextureBits,
                               const AttrContainer* Attributes, DefaultEndianFn&& DefaultEndian) {
    const uint32_t Tag = CanonicalKeyTag;
    Hash.Add(&Tag, sizeof(Tag));

    constexpr unsigned StreamoutWord = ExactWordIndex(0xA2ACu);
    static_assert(StreamoutWord < ExactKeyRegisterCount);
    const bool StreamoutEnabled = Words[StreamoutWord] != 0u;

    for (unsigned Index = 0u; Index < ExactKeyRegisterCount; ++Index) {
        const uint32_t Word = CanonicalRegisterValue(ExactKeyRegisters[Index], Words[Index], StreamoutEnabled);
        Hash.Add(&Word, sizeof(Word));
    }

    std::array<uint32_t, 36> NormalizedTextures{};
    for (unsigned Index = 0u; Index < 36u; ++Index)
        NormalizedTextures[Index] = CanonicalTextureBits(TextureBits[Index]);
    Hash.Add(NormalizedTextures.data(), sizeof(NormalizedTextures));

    const uint32_t AttributeCount = Attributes ? static_cast<uint32_t>(Attributes->size()) : 0u;
    Hash.Add(&AttributeCount, sizeof(AttributeCount));
    if (Attributes) {
        for (const auto& Attr : *Attributes) {
            const uint32_t Endian = (Attr.Endian == 3u) ? DefaultEndian(Attr.Format) : Attr.Endian;
            const uint32_t Data[] = {Attr.Semantic, Attr.Format, Endian, Attr.DestinationSelect,
                                     Attr.Buffer >= 16u ? 1u : 0u};
            Hash.Add(Data, sizeof(Data));
        }
    }
}

inline constexpr uint32_t TranslatorTextureBases[] = {0xE000u, 0xE460u};

inline bool TranslatorReadsRegister(uint32_t Reg) {
    for (const auto& Range : TranslatorRegisters) {
        if (Reg >= Range.First && Reg <= Range.Last) return true;
    }
    for (uint32_t Base : TranslatorTextureBases) {
        if (Reg >= Base && Reg < Base + 18u * 7u && ((Reg - Base) % 7u == 0u || (Reg - Base) % 7u == 4u)) {
            return true;
        }
    }
    return false;
}

} // namespace SplatPortEngine::Renderer::Gx2
