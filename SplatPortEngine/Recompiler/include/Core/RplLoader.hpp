#pragma once

#include "Core/ElfReader.hpp"
#include "Core/RplModule.hpp"
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace SplatPortEngine::Recompiler::Core::Rpl {

class RplLoader {
public:
    RplLoader() = default;

    std::optional<RplModule> Load(const std::filesystem::path& Path);
    std::optional<RplModule> Load(std::span<const uint8_t> Bytes, std::string ModuleName = "unknown");
    std::string_view LastError() const noexcept { return ErrorText; }

private:
    bool DecodeFileInfo(const Elf::ElfImage& Image, RplModule& Out);
    bool DecodeSections(const Elf::ElfImage& Image, RplModule& Out);
    bool DecodeSymbols(const Elf::ElfImage& Image, RplModule& Out);
    bool DecodeExports(const Elf::ElfImage& Image, RplModule& Out);
    bool DecodeImports(const Elf::ElfImage& Image, RplModule& Out);
    bool DecodeRelocs(const Elf::ElfImage& Image, RplModule& Out);
    std::vector<uint8_t> DecompressSection(const Elf::RawSection& Section);

    std::string ErrorText;
    Elf::ElfReader Reader;
};

} // namespace SplatPortEngine::Recompiler::Core::Rpl
