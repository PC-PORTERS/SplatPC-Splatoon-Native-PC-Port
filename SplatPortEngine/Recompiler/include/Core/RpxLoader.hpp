#pragma once

#include "Core/ElfReader.hpp"
#include "Core/RpxModule.hpp"
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace SplatPortEngine::Recompiler::Core::Rpx {

std::optional<uint32_t> AddressTakenImportSlot(const RpxModule& Module, size_t SymIndex, uint32_t SymAddress);

class RpxLoader {
public:
    RpxLoader() = default;

    std::optional<RpxModule> Load(const std::filesystem::path& Path);
    std::optional<RpxModule> Load(std::span<const uint8_t> Bytes, std::string ModuleName = "unknown");
    std::string_view LastError() const noexcept { return ErrorText; }

private:
    bool DecodeFileInfo(const Elf::ElfImage& Image, RpxModule& Out);
    bool DecodeSections(const Elf::ElfImage& Image, RpxModule& Out);
    bool DecodeSymbols(const Elf::ElfImage& Image, RpxModule& Out);
    bool DecodeExports(const Elf::ElfImage& Image, RpxModule& Out);
    bool DecodeImports(const Elf::ElfImage& Image, RpxModule& Out);
    bool DecodeRelocs(const Elf::ElfImage& Image, RpxModule& Out);
    std::vector<uint8_t> DecompressSection(const Elf::RawSection& Section);

    std::string ErrorText;
    Elf::ElfReader Reader;
};

} // namespace SplatPortEngine::Recompiler::Core::Rpx
