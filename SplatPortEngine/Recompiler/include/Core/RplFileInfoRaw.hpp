#pragma once

#include "Core/ElfConstants.hpp"

namespace SplatPortEngine::Recompiler::Core::Elf {

#pragma pack(push, 1)

struct RplFileInfoRaw {
    Elf32Word Magic;
    Elf32Word TextSize;
    Elf32Word TextAlign;
    Elf32Word DataSize;
    Elf32Word DataAlign;
    Elf32Word LoadSize;
    Elf32Word LoadAlign;
    Elf32Word TempSize;
    Elf32Word TrampAdjust;
    Elf32Word SdaBase;
    Elf32Word Sda2Base;
    Elf32Word StackSize;
    Elf32Word StringsOffset;
    Elf32Word Flags;
    Elf32Word HeapSize;
    Elf32Word TagOffset;
    Elf32Word MinVersion;
    Elf32Word CompressionLevel;
    Elf32Word TrampAddition;
    Elf32Word FileInfoPad;
    Elf32Word CafeSdkVersion;
    Elf32Word CafeSdkRevision;
    Elf32Half TlsModuleIndex;
    Elf32Half TlsAlignShift;
    Elf32Word RuntimeFileInfoSize;

    [[nodiscard]] uint32_t GetMagic() const noexcept { return FromBe(Magic); }
    [[nodiscard]] uint32_t GetTextSize() const noexcept { return FromBe(TextSize); }
    [[nodiscard]] uint32_t GetDataSize() const noexcept { return FromBe(DataSize); }
    [[nodiscard]] uint32_t GetSdaBase() const noexcept { return FromBe(SdaBase); }
    [[nodiscard]] uint32_t GetSda2Base() const noexcept { return FromBe(Sda2Base); }
    [[nodiscard]] uint32_t GetStackSize() const noexcept { return FromBe(StackSize); }
    [[nodiscard]] uint32_t GetFlags() const noexcept { return FromBe(Flags); }
    [[nodiscard]] uint32_t GetHeapSize() const noexcept { return FromBe(HeapSize); }
    [[nodiscard]] uint32_t GetMinVersion() const noexcept { return FromBe(MinVersion); }
    [[nodiscard]] uint32_t GetCafeSdkVersion() const noexcept { return FromBe(CafeSdkVersion); }
    [[nodiscard]] uint32_t GetCafeSdkRevision() const noexcept { return FromBe(CafeSdkRevision); }
    [[nodiscard]] uint16_t GetTlsModuleIndex() const noexcept { return FromBe(TlsModuleIndex); }
    [[nodiscard]] uint16_t GetTlsAlignShift() const noexcept { return FromBe(TlsAlignShift); }
    [[nodiscard]] bool IsValidMagic() const noexcept { return GetMagic() == 0xCAFE0402u; }
};
static_assert(sizeof(RplFileInfoRaw) == 0x60);

#pragma pack(pop)

} // namespace SplatPortEngine::Recompiler::Core::Elf
