#pragma once

#include "Core/ElfConstants.hpp"
#include <cstdint>
#include <string>

namespace SplatPortEngine::Recompiler::Core::Rpx {

struct RplFileInfo {
    uint32_t TextSize{0};
    uint32_t DataSize{0};
    uint32_t SdaBase{0};
    uint32_t Sda2Base{0};
    uint32_t StackSize{0};
    uint32_t Flags{0};
    uint32_t HeapSize{0};
    uint32_t MinVersion{0};
    uint32_t CafeSdkVersion{0};
    uint32_t CafeSdkRevision{0};
    uint16_t TlsModuleIndex{0};
    uint16_t TlsAlignShift{0};

    bool IsRpx() const noexcept { return (Flags & Elf::RplFlagIsRpx) != 0; }
    bool HasTls() const noexcept { return (Flags & Elf::RplFlagHasTls) != 0; }
    bool UsesSda() const noexcept { return (Flags & Elf::RplFlagUsedSda) != 0; }
};

struct RpxExport {
    uint32_t TlsOffset{0};
    uint32_t Address{0};
    std::string Name{};
    bool IsData{false};
};

struct RpxImport {
    uint32_t StubAddress{0};
    uint32_t TlsOffset{0};
    std::string Name{};
    std::string FromModule{};
    bool IsData{false};
};

} // namespace SplatPortEngine::Recompiler::Core::Rpx
