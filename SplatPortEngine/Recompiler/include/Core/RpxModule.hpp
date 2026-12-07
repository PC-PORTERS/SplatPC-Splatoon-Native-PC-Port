#pragma once

#include "Core/RpxMetadata.hpp"
#include "Core/RpxTypes.hpp"
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace SplatPortEngine::Recompiler::Core::Rpx {

struct RpxModule {
    std::string Name{};
    RplFileInfo FileInfo{};
    std::vector<RpxSection> Sections{};
    std::vector<RpxSymbol> Symbols{};
    std::vector<RpxReloc> Relocations{};
    std::vector<RpxExport> Exports{};
    std::vector<RpxImport> Imports{};
    uint32_t EntryPoint{0};

    const RpxSection* SectionByName(std::string_view TargetName) const noexcept {
        for (const auto& Sec : Sections) {
            if (Sec.Name == TargetName) return &Sec;
        }
        return nullptr;
    }

    const RpxSection* SectionAtAddr(uint32_t Addr) const noexcept {
        for (const auto& Sec : Sections) {
            if (Sec.Contains(Addr)) return &Sec;
        }
        return nullptr;
    }

    std::optional<uint32_t> ReadWord(uint32_t Addr) const noexcept {
        const auto* Sec = SectionAtAddr(Addr);
        if (!Sec) return std::nullopt;
        const uint8_t* Ptr = Sec->PtrAt(Addr);
        if (!Ptr) return std::nullopt;
        return (uint32_t(Ptr[0]) << 24) | (uint32_t(Ptr[1]) << 16) | (uint32_t(Ptr[2]) << 8) | uint32_t(Ptr[3]);
    }

    bool IsCodeAddr(uint32_t Addr) const noexcept {
        const auto* Sec = SectionAtAddr(Addr);
        return Sec && Sec->IsExecutable();
    }

    const RpxSymbol* SymbolAt(uint32_t Addr) const noexcept {
        for (const auto& Sym : Symbols) {
            if (Sym.Address == Addr) return &Sym;
        }
        return nullptr;
    }

    const RpxSymbol* SymbolNamed(std::string_view TargetName) const noexcept {
        for (const auto& Sym : Symbols) {
            if (Sym.Name == TargetName) return &Sym;
        }
        return nullptr;
    }

    const RpxExport* ExportNamed(std::string_view TargetName) const noexcept {
        for (const auto& Exp : Exports) {
            if (Exp.Name == TargetName) return &Exp;
        }
        return nullptr;
    }
};

} // namespace SplatPortEngine::Recompiler::Core::Rpx
