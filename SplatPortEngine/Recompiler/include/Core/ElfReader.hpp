#pragma once

#include "Core/ElfTypes.hpp"
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace SplatPortEngine::Recompiler::Core::Elf {

struct RawSection {
    Elf32Shdr Header{};
    std::string Name{};
    std::vector<uint8_t> Data{};
};

struct ElfImage {
    Elf32Ehdr Ehdr{};
    std::vector<Elf32Phdr> Phdrs{};
    std::vector<RawSection> Sections{};

    const RawSection* SectionByName(std::string_view TargetName) const noexcept;
    const RawSection* SectionByIndex(uint32_t Index) const noexcept;
    const RawSection* FirstSectionOfType(Elf32Word Type) const noexcept;
};

class ElfReader {
public:
    ElfReader() = default;

    std::optional<ElfImage> Parse(std::span<const uint8_t> Bytes);
    std::optional<ElfImage> Load(const std::filesystem::path& Path);
    std::string_view LastError() const noexcept { return ErrorText; }

private:
    bool ValidateIdent(std::span<const uint8_t> Bytes);
    bool ParsePhdrs(std::span<const uint8_t> Bytes, const Elf32Ehdr& Header, ElfImage& Out);
    bool ParseShdrs(std::span<const uint8_t> Bytes, const Elf32Ehdr& Header, ElfImage& Out);
    bool ResolveSectionNames(ElfImage& Out);

    std::string ErrorText;
};

} // namespace SplatPortEngine::Recompiler::Core::Elf
