#pragma once

#include "Core/RpxMetadata.hpp"
#include "Core/RpxTypes.hpp"
#include <string>
#include <string_view>
#include <vector>

namespace SplatPortEngine::Recompiler::Core::Rpl {

using RplExport = Rpx::RpxExport;
using RplImport = Rpx::RpxImport;
using RplSection = Rpx::RpxSection;
using RplSymbol = Rpx::RpxSymbol;
using RplReloc = Rpx::RpxReloc;
using RplFileInfo = Rpx::RplFileInfo;

struct RplModule {
    std::string Name{};
    RplFileInfo FileInfo{};
    std::vector<RplSection> Sections{};
    std::vector<RplSymbol> Symbols{};
    std::vector<RplReloc> Relocations{};
    std::vector<RplExport> Exports{};
    std::vector<RplImport> Imports{};

    const RplSection* SectionByName(std::string_view TargetName) const noexcept {
        for (const auto& Sec : Sections) {
            if (Sec.Name == TargetName) return &Sec;
        }
        return nullptr;
    }

    const RplExport* ExportNamed(std::string_view TargetName) const noexcept {
        for (const auto& Exp : Exports) {
            if (Exp.Name == TargetName) return &Exp;
        }
        return nullptr;
    }

    const RplSymbol* SymbolNamed(std::string_view TargetName) const noexcept {
        for (const auto& Sym : Symbols) {
            if (Sym.Name == TargetName) return &Sym;
        }
        return nullptr;
    }

    bool HasExport(std::string_view TargetName) const noexcept { return ExportNamed(TargetName) != nullptr; }
};

} // namespace SplatPortEngine::Recompiler::Core::Rpl
