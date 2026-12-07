#include "Core/RplLoader.hpp"
#include "Core/ElfSymbols.hpp"
#include "Core/RplFileInfoRaw.hpp"
#include "Utils.hpp"
#include <cstring>
#include <zlib.h>

namespace SplatPortEngine::Recompiler::Core::Rpl {

std::optional<RplModule> RplLoader::Load(const std::filesystem::path& Path) {
    auto Bytes = Utils::ReadBinaryFile(Path.string(), &ErrorText);
    if (!Bytes) {
        Utils::TraceLog(Utils::LogLevel::Error, "Rpl", "%s", ErrorText.c_str());
        return std::nullopt;
    }
    return Load(*Bytes, Path.stem().string());
}

std::optional<RplModule> RplLoader::Load(std::span<const uint8_t> Bytes, std::string ModuleName) {
    ErrorText.clear();
    auto Image = Reader.Parse(Bytes);
    if (!Image) {
        ErrorText = std::string(Reader.LastError());
        return std::nullopt;
    }

    RplModule Out;
    Out.Name = std::move(ModuleName);
    if (!DecodeFileInfo(*Image, Out) || !DecodeSections(*Image, Out) || !DecodeSymbols(*Image, Out) ||
        !DecodeExports(*Image, Out) || !DecodeImports(*Image, Out) || !DecodeRelocs(*Image, Out)) {
        return std::nullopt;
    }
    return Out;
}

bool RplLoader::DecodeFileInfo(const Elf::ElfImage& Image, RplModule& Out) {
    const auto* Sec = Image.FirstSectionOfType(Elf::ShtRplFileInfo);
    if (!Sec || Sec->Data.size() < sizeof(Elf::RplFileInfoRaw)) {
        ErrorText = "Missing or truncated SHT_RPL_FILEINFO";
        return false;
    }
    Elf::RplFileInfoRaw Raw{};
    std::memcpy(&Raw, Sec->Data.data(), sizeof(Raw));
    if (!Raw.IsValidMagic()) {
        ErrorText = "Invalid RplFileInfo magic in RPL";
        return false;
    }
    auto& Info = Out.FileInfo;
    Info.TextSize = Raw.GetTextSize();
    Info.DataSize = Raw.GetDataSize();
    Info.SdaBase = Raw.GetSdaBase();
    Info.Sda2Base = Raw.GetSda2Base();
    Info.StackSize = Raw.GetStackSize();
    Info.Flags = Raw.GetFlags();
    Info.HeapSize = Raw.GetHeapSize();
    Info.MinVersion = Raw.GetMinVersion();
    Info.CafeSdkVersion = Raw.GetCafeSdkVersion();
    Info.CafeSdkRevision = Raw.GetCafeSdkRevision();
    Info.TlsModuleIndex = Raw.GetTlsModuleIndex();
    Info.TlsAlignShift = Raw.GetTlsAlignShift();
    return true;
}

bool RplLoader::DecodeSections(const Elf::ElfImage& Image, RplModule& Out) {
    for (uint32_t Index = 0; Index < Image.Sections.size(); ++Index) {
        const auto& Src = Image.Sections[Index];
        if (!(Src.Header.Flags() & Elf::ShfAlloc)) continue;
        RplSection Sec;
        Sec.Index = Index;
        Sec.Name = Src.Name;
        Sec.Address = Src.Header.Addr();
        Sec.Size = Src.Header.Size();
        Sec.Flags = Src.Header.Flags();
        Sec.Type = Src.Header.Type();
        Sec.Alignment = Src.Header.Addralign();
        Sec.Data = Src.Header.IsRplZlibCompressed() ? DecompressSection(Src) : Src.Data;
        if (Src.Header.IsRplZlibCompressed() && Sec.Data.empty() && Sec.Size > 0) return false;
        Out.Sections.push_back(std::move(Sec));
    }
    return true;
}

bool RplLoader::DecodeSymbols(const Elf::ElfImage& Image, RplModule& Out) {
    const auto* Symtab = Image.SectionByName(".symtab");
    if (!Symtab) return true;
    const auto* Strtab = Image.SectionByName(".strtab");
    const char* Strings = Strtab ? reinterpret_cast<const char*>(Strtab->Data.data()) : nullptr;
    const size_t StrSize = Strtab ? Strtab->Data.size() : 0;
    const size_t SymCount = Symtab->Data.size() / sizeof(Elf::Elf32Sym);
    Out.Symbols.reserve(SymCount);
    for (size_t Index = 0; Index < SymCount; ++Index) {
        Elf::Elf32Sym Raw{};
        std::memcpy(&Raw, Symtab->Data.data() + Index * sizeof(Raw), sizeof(Raw));
        RplSymbol Sym;
        Sym.Address = Raw.Value();
        Sym.Size = Raw.Size();
        Sym.Binding = Raw.Bind();
        Sym.Type = Raw.Type();
        Sym.SectionIndex = Raw.Shndx();
        const uint32_t NameOff = Raw.Name();
        if (Strings && NameOff < StrSize) Sym.Name = Strings + NameOff;
        Out.Symbols.push_back(std::move(Sym));
    }
    return true;
}

bool RplLoader::DecodeExports(const Elf::ElfImage& Image, RplModule& Out) {
    for (const auto& Sec : Image.Sections) {
        if (Sec.Header.Type() != Elf::ShtRplExports || Sec.Data.size() < 8) continue;
        uint32_t RawCount = 0;
        std::memcpy(&RawCount, Sec.Data.data(), 4);
        const uint32_t Count = Elf::FromBe(RawCount);
        const uint8_t* Ptr = Sec.Data.data() + 8;
        for (uint32_t Index = 0; Index < Count && (Ptr + 12) <= Sec.Data.data() + Sec.Data.size(); ++Index, Ptr += 12) {
            uint32_t Tls = 0, Addr = 0, NameOff = 0;
            std::memcpy(&Tls, Ptr, 4);
            std::memcpy(&Addr, Ptr + 4, 4);
            std::memcpy(&NameOff, Ptr + 8, 4);
            RplExport Exp;
            Exp.TlsOffset = Elf::FromBe(Tls);
            Exp.Address = Elf::FromBe(Addr);
            NameOff = Elf::FromBe(NameOff);
            if (NameOff < Sec.Data.size()) Exp.Name = reinterpret_cast<const char*>(Sec.Data.data() + NameOff);
            Exp.IsData = (Exp.TlsOffset & 1u) != 0;
            Exp.TlsOffset &= ~1u;
            Out.Exports.push_back(std::move(Exp));
        }
    }
    return true;
}

bool RplLoader::DecodeImports(const Elf::ElfImage& Image, RplModule& Out) {
    for (const auto& Sec : Image.Sections) {
        if (Sec.Header.Type() != Elf::ShtRplImports || Sec.Data.size() < 8) continue;
        const std::string ModName = Sec.Name.size() > 9 ? Sec.Name.substr(9) : std::string();
        uint32_t RawCount = 0;
        std::memcpy(&RawCount, Sec.Data.data(), 4);
        const uint32_t Count = Elf::FromBe(RawCount);
        const uint8_t* Ptr = Sec.Data.data() + 8;
        for (uint32_t Index = 0; Index < Count && (Ptr + 12) <= Sec.Data.data() + Sec.Data.size(); ++Index, Ptr += 12) {
            uint32_t Tls = 0, Addr = 0, NameOff = 0;
            std::memcpy(&Tls, Ptr, 4);
            std::memcpy(&Addr, Ptr + 4, 4);
            std::memcpy(&NameOff, Ptr + 8, 4);
            RplImport Imp;
            Imp.TlsOffset = Elf::FromBe(Tls);
            Imp.StubAddress = Elf::FromBe(Addr);
            NameOff = Elf::FromBe(NameOff);
            if (NameOff < Sec.Data.size()) Imp.Name = reinterpret_cast<const char*>(Sec.Data.data() + NameOff);
            Imp.FromModule = ModName;
            Imp.IsData = (Imp.TlsOffset & 1u) != 0;
            Imp.TlsOffset &= ~1u;
            Out.Imports.push_back(std::move(Imp));
        }
    }
    return true;
}

bool RplLoader::DecodeRelocs(const Elf::ElfImage& Image, RplModule& Out) {
    for (const auto& Sec : Image.Sections) {
        if (Sec.Header.Type() != Elf::ShtRela) continue;
        const size_t Count = Sec.Data.size() / sizeof(Elf::Elf32Rela);
        for (size_t Index = 0; Index < Count; ++Index) {
            Elf::Elf32Rela Raw{};
            std::memcpy(&Raw, Sec.Data.data() + Index * sizeof(Raw), sizeof(Raw));
            RplReloc Rel;
            Rel.Offset = Raw.Offset();
            Rel.SymIndex = Raw.SymIndex();
            Rel.Type = Raw.RelocType();
            Rel.Addend = Raw.Addend();
            if (Rel.SymIndex < Out.Symbols.size()) Rel.SymName = Out.Symbols[Rel.SymIndex].Name;
            Out.Relocations.push_back(std::move(Rel));
        }
    }
    return true;
}

std::vector<uint8_t> RplLoader::DecompressSection(const Elf::RawSection& Section) {
    if (Section.Data.size() < 4) return {};
    uint32_t BeSize = 0;
    std::memcpy(&BeSize, Section.Data.data(), 4);
    const uint32_t UncompressedSize = Elf::FromBe(BeSize);
    std::vector<uint8_t> Out(UncompressedSize);
    uLongf DestLen = UncompressedSize;
    if (uncompress(Out.data(), &DestLen, Section.Data.data() + 4, static_cast<uLong>(Section.Data.size() - 4)) !=
        Z_OK) {
        ErrorText = "zlib decompress failed for RPL section '" + Section.Name + "'";
        return {};
    }
    Out.resize(DestLen);
    return Out;
}

} // namespace SplatPortEngine::Recompiler::Core::Rpl
