#pragma once

#include "Core/ElfConstants.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace SplatPortEngine::Recompiler::Core::Rpx {

struct RpxSymbol {
    uint32_t Address{0};
    uint32_t Size{0};
    std::string Name{};
    uint8_t Binding{0};
    uint8_t Type{0};
    uint16_t SectionIndex{0};

    bool IsFunction() const noexcept { return Type == Elf::SttFunc; }
    bool IsObject() const noexcept { return Type == Elf::SttObject; }
    bool IsGlobal() const noexcept { return Binding == Elf::StbGlobal; }
    bool IsLocal() const noexcept { return Binding == Elf::StbLocal; }
    bool IsWeak() const noexcept { return Binding == Elf::StbWeak; }
};

struct RpxReloc {
    uint32_t Offset{0};
    uint32_t SymIndex{0};
    uint32_t Type{0};
    int32_t Addend{0};
    std::optional<std::string> SymName{};
    std::optional<uint32_t> SymValue{};
};

struct RpxSection {
    std::string Name{};
    uint32_t Address{0};
    uint32_t Size{0};
    uint32_t Alignment{1};
    std::vector<uint8_t> Data{};
    uint32_t Flags{0};
    uint32_t Type{0};
    uint32_t Index{0};

    bool IsExecutable() const noexcept { return (Flags & Elf::ShfExecInstr) != 0; }
    bool IsWritable() const noexcept { return (Flags & Elf::ShfWrite) != 0; }
    bool IsAllocated() const noexcept { return (Flags & Elf::ShfAlloc) != 0; }
    bool Contains(uint32_t Addr) const noexcept { return Addr >= Address && Addr < Address + Size; }
    const uint8_t* PtrAt(uint32_t Addr) const noexcept {
        return Contains(Addr) ? (Data.data() + (Addr - Address)) : nullptr;
    }
};

} // namespace SplatPortEngine::Recompiler::Core::Rpx
