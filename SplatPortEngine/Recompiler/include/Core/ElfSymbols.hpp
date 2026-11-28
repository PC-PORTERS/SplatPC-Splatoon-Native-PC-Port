#pragma once

#include "Core/ElfConstants.hpp"

namespace SplatPortEngine::Recompiler::Core::Elf {

#pragma pack(push, 1)

struct Elf32Sym {
    Elf32Word StName;
    Elf32Addr StValue;
    Elf32Word StSize;
    Elf32Byte StInfo;
    Elf32Byte StOther;
    Elf32Half StShndx;

    [[nodiscard]] Elf32Word Name() const noexcept { return FromBe(StName); }
    [[nodiscard]] Elf32Addr Value() const noexcept { return FromBe(StValue); }
    [[nodiscard]] Elf32Word Size() const noexcept { return FromBe(StSize); }
    [[nodiscard]] Elf32Half Shndx() const noexcept { return FromBe(StShndx); }
    [[nodiscard]] uint8_t Bind() const noexcept { return Elf32StBind(StInfo); }
    [[nodiscard]] uint8_t Type() const noexcept { return Elf32StType(StInfo); }
};
static_assert(sizeof(Elf32Sym) == 16);

struct Elf32Rel {
    Elf32Addr ROffset;
    Elf32Word RInfo;

    [[nodiscard]] Elf32Addr Offset() const noexcept { return FromBe(ROffset); }
    [[nodiscard]] Elf32Word InfoRaw() const noexcept { return FromBe(RInfo); }
    [[nodiscard]] Elf32Word SymIndex() const noexcept { return Elf32RSym(InfoRaw()); }
    [[nodiscard]] Elf32Word RelocType() const noexcept { return Elf32RType(InfoRaw()); }
};
static_assert(sizeof(Elf32Rel) == 8);

struct Elf32Rela {
    Elf32Addr ROffset;
    Elf32Word RInfo;
    Elf32Sword RAddend;

    [[nodiscard]] Elf32Addr Offset() const noexcept { return FromBe(ROffset); }
    [[nodiscard]] Elf32Word InfoRaw() const noexcept { return FromBe(RInfo); }
    [[nodiscard]] Elf32Sword Addend() const noexcept { return FromBe(RAddend); }
    [[nodiscard]] Elf32Word SymIndex() const noexcept { return Elf32RSym(InfoRaw()); }
    [[nodiscard]] Elf32Word RelocType() const noexcept { return Elf32RType(InfoRaw()); }
};
static_assert(sizeof(Elf32Rela) == 12);

#pragma pack(pop)

} // namespace SplatPortEngine::Recompiler::Core::Elf
