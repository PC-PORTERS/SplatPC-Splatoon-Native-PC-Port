#include "Core/ElfReader.hpp"
#include "Utils.hpp"
#include <cstring>
#include <zlib.h>

namespace SplatPortEngine::Recompiler::Core::Elf {

const RawSection* ElfImage::SectionByName(std::string_view TargetName) const noexcept {
    for (const auto& Sec : Sections) {
        if (Sec.Name == TargetName) return &Sec;
    }
    return nullptr;
}

const RawSection* ElfImage::SectionByIndex(uint32_t Index) const noexcept {
    return Index < Sections.size() ? &Sections[Index] : nullptr;
}

const RawSection* ElfImage::FirstSectionOfType(Elf32Word Type) const noexcept {
    for (const auto& Sec : Sections) {
        if (Sec.Header.Type() == Type) return &Sec;
    }
    return nullptr;
}

std::optional<ElfImage> ElfReader::Load(const std::filesystem::path& Path) {
    auto Bytes = Utils::ReadBinaryFile(Path.string(), &ErrorText);
    if (!Bytes) {
        Utils::TraceLog(Utils::LogLevel::Error, "Elf", "%s", ErrorText.c_str());
        return std::nullopt;
    }
    return Parse(*Bytes);
}

std::optional<ElfImage> ElfReader::Parse(std::span<const uint8_t> Bytes) {
    ErrorText.clear();
    if (!ValidateIdent(Bytes)) return std::nullopt;

    ElfImage Image;
    std::memcpy(&Image.Ehdr, Bytes.data(), sizeof(Elf32Ehdr));

    if (!ParsePhdrs(Bytes, Image.Ehdr, Image)) return std::nullopt;
    if (!ParseShdrs(Bytes, Image.Ehdr, Image)) return std::nullopt;
    if (!ResolveSectionNames(Image)) return std::nullopt;
    return Image;
}

bool ElfReader::ValidateIdent(std::span<const uint8_t> Bytes) {
    auto Fail = [&](const char* Msg) {
        ErrorText = Msg;
        Utils::TraceLog(Utils::LogLevel::Error, "Elf", "%s", Msg);
        return false;
    };
    if (Bytes.size() < sizeof(Elf32Ehdr)) return Fail("File too small to be an ELF");
    if (Bytes[EiMag0] != ElfMag0 || Bytes[EiMag1] != ElfMag1 || Bytes[EiMag2] != ElfMag2 || Bytes[EiMag3] != ElfMag3) {
        return Fail("Not an ELF file (bad magic)");
    }
    if (Bytes[EiClass] != ElfClass32) return Fail("Only ELF32 is supported");
    if (Bytes[EiData] != ElfData2Msb) return Fail("Only big-endian ELF is supported");
    return true;
}

bool ElfReader::ParsePhdrs(std::span<const uint8_t> Bytes, const Elf32Ehdr& Header, ElfImage& Out) {
    const uint32_t Phoff = Header.Phoff();
    const uint16_t Phnum = Header.Phnum();
    const uint16_t Phentsize = Header.Phentsize();
    if (Phnum == 0) return true;
    if (Phoff + static_cast<uint64_t>(Phnum) * Phentsize > Bytes.size()) {
        ErrorText = "Program header table extends beyond EOF";
        Utils::TraceLog(Utils::LogLevel::Error, "Elf", "%s", ErrorText.c_str());
        return false;
    }
    Out.Phdrs.resize(Phnum);
    for (uint16_t Index = 0; Index < Phnum; ++Index) {
        std::memcpy(&Out.Phdrs[Index], Bytes.data() + Phoff + Index * Phentsize, sizeof(Elf32Phdr));
    }
    return true;
}

bool ElfReader::ParseShdrs(std::span<const uint8_t> Bytes, const Elf32Ehdr& Header, ElfImage& Out) {
    const uint32_t Shoff = Header.Shoff();
    const uint16_t Shnum = Header.Shnum();
    const uint16_t Shentsize = Header.Shentsize();
    if (Shnum == 0) return true;
    if (Shoff + static_cast<uint64_t>(Shnum) * Shentsize > Bytes.size()) {
        ErrorText = "Section header table extends beyond EOF";
        Utils::TraceLog(Utils::LogLevel::Error, "Elf", "%s", ErrorText.c_str());
        return false;
    }

    Out.Sections.resize(Shnum);
    for (uint16_t Index = 0; Index < Shnum; ++Index) {
        Elf32Shdr& Sh = Out.Sections[Index].Header;
        std::memcpy(&Sh, Bytes.data() + Shoff + Index * Shentsize, sizeof(Elf32Shdr));
        const uint32_t Off = Sh.Offset();
        const uint32_t Size = Sh.Size();
        if (Sh.Type() == ShtNobits || Size == 0) continue;
        if (uint64_t(Off) + Size > Bytes.size()) {
            ErrorText = "Section " + std::to_string(Index) + " extends beyond EOF";
            Utils::TraceLog(Utils::LogLevel::Error, "Elf", "%s", ErrorText.c_str());
            return false;
        }
        Out.Sections[Index].Data.assign(Bytes.data() + Off, Bytes.data() + Off + Size);
        if (Sh.IsRplZlibCompressed()) {
            const auto& Packed = Out.Sections[Index].Data;
            if (Packed.size() < 4) {
                ErrorText = "Truncated compressed section " + std::to_string(Index);
                Utils::TraceLog(Utils::LogLevel::Error, "Elf", "%s", ErrorText.c_str());
                return false;
            }
            uint32_t BeSize = 0;
            std::memcpy(&BeSize, Packed.data(), sizeof(BeSize));
            const uint32_t DecodedSize = FromBe(BeSize);
            std::vector<uint8_t> Decoded(DecodedSize);
            uLongf ActualSize = DecodedSize;
            const int Status =
                uncompress(Decoded.data(), &ActualSize, Packed.data() + 4, static_cast<uLong>(Packed.size() - 4));
            if (Status != Z_OK || ActualSize != DecodedSize) {
                ErrorText = "Invalid compressed section " + std::to_string(Index);
                Utils::TraceLog(Utils::LogLevel::Error, "Elf", "%s", ErrorText.c_str());
                return false;
            }
            Out.Sections[Index].Data = std::move(Decoded);
            Sh.ShSize = FromBe(DecodedSize);
            Sh.ShFlags = FromBe(Sh.Flags() & ~ShfRplZlib);
        }
    }
    return true;
}

bool ElfReader::ResolveSectionNames(ElfImage& Out) {
    const uint16_t Shstrndx = Out.Ehdr.Shstrndx();
    if (Shstrndx == ShnUndef || Shstrndx >= Out.Sections.size()) return true;
    const auto& Strtab = Out.Sections[Shstrndx].Data;
    for (auto& Sec : Out.Sections) {
        const uint32_t NameOff = Sec.Header.Name();
        if (NameOff < Strtab.size()) {
            const char* Start = reinterpret_cast<const char*>(Strtab.data() + NameOff);
            const auto* End = static_cast<const char*>(std::memchr(Start, 0, Strtab.size() - NameOff));
            if (!End) {
                ErrorText = "Unterminated section name";
                Utils::TraceLog(Utils::LogLevel::Error, "Elf", "%s", ErrorText.c_str());
                return false;
            }
            Sec.Name.assign(Start, End);
        }
    }
    return true;
}

} // namespace SplatPortEngine::Recompiler::Core::Elf
