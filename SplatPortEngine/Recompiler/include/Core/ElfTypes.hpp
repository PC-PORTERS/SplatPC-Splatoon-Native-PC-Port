#pragma once

#include "Core/ElfConstants.hpp"

namespace SplatPortEngine::Recompiler::Core::Elf {

#pragma pack(push, 1)

struct Elf32Ehdr {
    uint8_t EIdent[EiNident];
    Elf32Half EType;
    Elf32Half EMachine;
    Elf32Word EVersion;
    Elf32Addr EEntry;
    Elf32Off EPhoff;
    Elf32Off EShoff;
    Elf32Word EFlags;
    Elf32Half EEhsize;
    Elf32Half EPhentsize;
    Elf32Half EPhnum;
    Elf32Half EShentsize;
    Elf32Half EShnum;
    Elf32Half EShstrndx;

    [[nodiscard]] Elf32Half Type() const noexcept { return FromBe(EType); }
    [[nodiscard]] Elf32Half Machine() const noexcept { return FromBe(EMachine); }
    [[nodiscard]] Elf32Word Version() const noexcept { return FromBe(EVersion); }
    [[nodiscard]] Elf32Addr Entry() const noexcept { return FromBe(EEntry); }
    [[nodiscard]] Elf32Off Phoff() const noexcept { return FromBe(EPhoff); }
    [[nodiscard]] Elf32Off Shoff() const noexcept { return FromBe(EShoff); }
    [[nodiscard]] Elf32Word Flags() const noexcept { return FromBe(EFlags); }
    [[nodiscard]] Elf32Half Phentsize() const noexcept { return FromBe(EPhentsize); }
    [[nodiscard]] Elf32Half Phnum() const noexcept { return FromBe(EPhnum); }
    [[nodiscard]] Elf32Half Shentsize() const noexcept { return FromBe(EShentsize); }
    [[nodiscard]] Elf32Half Shnum() const noexcept { return FromBe(EShnum); }
    [[nodiscard]] Elf32Half Shstrndx() const noexcept { return FromBe(EShstrndx); }
};
static_assert(sizeof(Elf32Ehdr) == 52);

struct Elf32Shdr {
    Elf32Word ShName;
    Elf32Word ShType;
    Elf32Word ShFlags;
    Elf32Addr ShAddr;
    Elf32Off ShOffset;
    Elf32Word ShSize;
    Elf32Word ShLink;
    Elf32Word ShInfo;
    Elf32Word ShAddralign;
    Elf32Word ShEntsize;

    [[nodiscard]] Elf32Word Name() const noexcept { return FromBe(ShName); }
    [[nodiscard]] Elf32Word Type() const noexcept { return FromBe(ShType); }
    [[nodiscard]] Elf32Word Flags() const noexcept { return FromBe(ShFlags); }
    [[nodiscard]] Elf32Addr Addr() const noexcept { return FromBe(ShAddr); }
    [[nodiscard]] Elf32Off Offset() const noexcept { return FromBe(ShOffset); }
    [[nodiscard]] Elf32Word Size() const noexcept { return FromBe(ShSize); }
    [[nodiscard]] Elf32Word Link() const noexcept { return FromBe(ShLink); }
    [[nodiscard]] Elf32Word Info() const noexcept { return FromBe(ShInfo); }
    [[nodiscard]] Elf32Word Addralign() const noexcept { return FromBe(ShAddralign); }
    [[nodiscard]] Elf32Word Entsize() const noexcept { return FromBe(ShEntsize); }
    [[nodiscard]] bool IsRplZlibCompressed() const noexcept { return (Flags() & ShfRplZlib) != 0; }
};
static_assert(sizeof(Elf32Shdr) == 40);

struct Elf32Phdr {
    Elf32Word PType;
    Elf32Off POffset;
    Elf32Addr PVaddr;
    Elf32Addr PPaddr;
    Elf32Word PFilesz;
    Elf32Word PMemsz;
    Elf32Word PFlags;
    Elf32Word PAlign;

    [[nodiscard]] Elf32Word Type() const noexcept { return FromBe(PType); }
    [[nodiscard]] Elf32Off Offset() const noexcept { return FromBe(POffset); }
    [[nodiscard]] Elf32Addr Vaddr() const noexcept { return FromBe(PVaddr); }
    [[nodiscard]] Elf32Word Filesz() const noexcept { return FromBe(PFilesz); }
    [[nodiscard]] Elf32Word Memsz() const noexcept { return FromBe(PMemsz); }
};
static_assert(sizeof(Elf32Phdr) == 32);

#pragma pack(pop)

} // namespace SplatPortEngine::Recompiler::Core::Elf
