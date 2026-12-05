#include "Core/RpxLoader.hpp"
#include "Core/ElfSymbols.hpp"
#include "Core/RplFileInfoRaw.hpp"
#include "Utils.hpp"
#include <cstring>
#include <zlib.h>

namespace SplatPortEngine::Recompiler::Core::Rpx {

std::optional<RpxModule> RpxLoader::Load(const std::filesystem::path& Path) {
    auto Bytes = Utils::ReadBinaryFile(Path.string(), &ErrorText);
    if (!Bytes) {
        Utils::TraceLog(Utils::LogLevel::Error, "Rpx", "%s", ErrorText.c_str());
        return std::nullopt;
    }
    return Load(*Bytes, Path.stem().string());
}

std::optional<RpxModule> RpxLoader::Load(std::span<const uint8_t> Bytes, std::string ModuleName) {
    ErrorText.clear();
    auto Image = Reader.Parse(Bytes);
    if (!Image) {
        ErrorText = std::string(Reader.LastError());
        return std::nullopt;
    }

    RpxModule Out;
    Out.Name = std::move(ModuleName);
    Out.EntryPoint = Image->Ehdr.Entry();

    if (!DecodeFileInfo(*Image, Out) || !DecodeSections(*Image, Out) || !DecodeSymbols(*Image, Out) ||
        !DecodeExports(*Image, Out) || !DecodeRelocs(*Image, Out) || !DecodeImports(*Image, Out)) {
        return std::nullopt;
    }
    return Out;
}

bool RpxLoader::DecodeFileInfo(const Elf::ElfImage& Image, RpxModule& Out) {
    const auto* Sec = Image.FirstSectionOfType(Elf::ShtRplFileInfo);
    if (!Sec || Sec->Data.size() < sizeof(Elf::RplFileInfoRaw)) {
        ErrorText = "Missing or truncated SHT_RPL_FILEINFO section";
        Utils::TraceLog(Utils::LogLevel::Error, "Rpx", "%s", ErrorText.c_str());
        return false;
    }
    Elf::RplFileInfoRaw Raw{};
    std::memcpy(&Raw, Sec->Data.data(), sizeof(Raw));
    if (!Raw.IsValidMagic()) {
        ErrorText = "Invalid RplFileInfo magic";
        Utils::TraceLog(Utils::LogLevel::Error, "Rpx", "%s", ErrorText.c_str());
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

bool RpxLoader::DecodeSections(const Elf::ElfImage& Image, RpxModule& Out) {
    for (uint32_t Index = 0; Index < Image.Sections.size(); ++Index) {
        const auto& Src = Image.Sections[Index];
        if (!(Src.Header.Flags() & Elf::ShfAlloc)) continue;

        RpxSection Sec;
        Sec.Index = Index;
        Sec.Name = Src.Name;
        Sec.Address = Src.Header.Addr();
        Sec.Size = Src.Header.Size();
        Sec.Flags = Src.Header.Flags();
        Sec.Type = Src.Header.Type();
        Sec.Alignment = Src.Header.Addralign();

        if (Src.Header.IsRplZlibCompressed()) {
            Sec.Data = DecompressSection(Src);
            if (Sec.Data.empty() && Sec.Size > 0) return false;
            Sec.Size = static_cast<uint32_t>(Sec.Data.size());
        } else {
            Sec.Data = Src.Data;
        }
        Out.Sections.push_back(std::move(Sec));
    }

    const uint16_t Shstrndx = Image.Ehdr.Shstrndx();
    if (Shstrndx < Image.Sections.size()) {
        const auto& RawStrtab = Image.Sections[Shstrndx];
        const std::vector<uint8_t> Strtab =
            RawStrtab.Header.IsRplZlibCompressed() ? DecompressSection(RawStrtab) : RawStrtab.Data;
        if (!Strtab.empty()) {
            for (auto& Sec : Out.Sections) {
                const uint32_t NameOff = Image.Sections[Sec.Index].Header.Name();
                if (NameOff < Strtab.size()) {
                    const char* Ptr = reinterpret_cast<const char*>(Strtab.data() + NameOff);
                    Sec.Name = std::string(Ptr, strnlen(Ptr, Strtab.size() - NameOff));
                }
            }
        }
    }
    return true;
}

std::vector<uint8_t> RpxLoader::DecompressSection(const Elf::RawSection& Section) {
    if (Section.Data.size() < 4) return {};
    uint32_t BeSize = 0;
    std::memcpy(&BeSize, Section.Data.data(), sizeof(BeSize));
    const uint32_t UncompressedSize = Elf::FromBe(BeSize);

    std::vector<uint8_t> Out(UncompressedSize);
    uLongf DestLen = UncompressedSize;
    const int Ret =
        uncompress(Out.data(), &DestLen, Section.Data.data() + 4, static_cast<uLong>(Section.Data.size() - 4));
    if (Ret != Z_OK) {
        ErrorText = "zlib decompress failed for section '" + Section.Name + "'";
        Utils::TraceLog(Utils::LogLevel::Error, "Rpx", "%s", ErrorText.c_str());
        return {};
    }
    Out.resize(DestLen);
    return Out;
}

} // namespace SplatPortEngine::Recompiler::Core::Rpx
