#include "Utils.hpp"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace SplatPortEngine::Utils {

std::optional<std::string> ReadTextFile(const std::string& Path, std::string* OutError) {
    std::ifstream File(Path, std::ios::binary);
    if (!File) {
        if (OutError) *OutError = "Cannot open file: " + Path;
        return std::nullopt;
    }
    std::ostringstream Stream;
    Stream << File.rdbuf();
    if (File.bad()) {
        if (OutError) *OutError = "Failed reading file: " + Path;
        return std::nullopt;
    }
    return Stream.str();
}

std::optional<std::vector<uint8_t>> ReadBinaryFile(const std::string& Path, std::string* OutError) {
    std::ifstream File(Path, std::ios::binary | std::ios::ate);
    if (!File) {
        if (OutError) *OutError = "Cannot open binary file: " + Path;
        return std::nullopt;
    }
    const auto Size = File.tellg();
    if (Size < 0) {
        if (OutError) *OutError = "Cannot size binary file: " + Path;
        return std::nullopt;
    }
    std::vector<uint8_t> Data(static_cast<size_t>(Size));
    File.seekg(0, std::ios::beg);
    if (Size > 0 && !File.read(reinterpret_cast<char*>(Data.data()), Size)) {
        if (OutError) *OutError = "Failed reading binary file: " + Path;
        return std::nullopt;
    }
    return Data;
}

bool WriteTextFile(const std::string& Path, std::string_view Content, std::string* OutError) {
    std::error_code Ec;
    const std::filesystem::path FsPath(Path);
    if (FsPath.has_parent_path()) std::filesystem::create_directories(FsPath.parent_path(), Ec);
    std::ofstream File(Path, std::ios::binary | std::ios::trunc);
    if (!File) {
        if (OutError) *OutError = "Cannot write file: " + Path;
        return false;
    }
    File.write(Content.data(), static_cast<std::streamsize>(Content.size()));
    File.flush();
    File.close();
    if (!File) {
        if (OutError) *OutError = "Write error: " + Path;
        return false;
    }
    return true;
}

bool WriteFileIfChanged(const std::string& Path, std::string_view Content, std::string* OutError) {
    if (const auto Existing = ReadTextFile(Path, nullptr); Existing && *Existing == Content) {
        return true;
    }
    return WriteTextFile(Path, Content, OutError);
}

bool ReadFileBytes(const std::filesystem::path& Path, std::vector<uint8_t>& Out) {
    std::error_code Error;
    const auto Sz = std::filesystem::file_size(Path, Error);
    if (Error || Sz > (16ull << 30) || Sz > SIZE_MAX) return false;
    std::FILE* File = std::fopen(Path.string().c_str(), "rb");
    if (!File) return false;
    Out.resize(static_cast<size_t>(Sz));
    size_t Pos = 0u;
    while (Pos < Out.size()) {
        const size_t Chunk = std::min<size_t>(Out.size() - Pos, 64u << 20);
        const size_t N = std::fread(Out.data() + Pos, 1u, Chunk, File);
        if (N == 0u) break;
        Pos += N;
    }
    std::fclose(File);
    return Pos == Out.size();
}

bool WriteFileAtomic(const std::filesystem::path& Path, const std::filesystem::path& Tmp, const void* Data,
                     size_t Size) {
    std::error_code Error;
    if (Path.has_parent_path()) std::filesystem::create_directories(Path.parent_path(), Error);
    if (Tmp.has_parent_path()) std::filesystem::create_directories(Tmp.parent_path(), Error);
    std::FILE* File = std::fopen(Tmp.string().c_str(), "wb");
    if (!File) return false;
    bool Ok = (Size == 0u) || (std::fwrite(Data, 1u, Size, File) == Size);
    Ok = (std::fclose(File) == 0) && Ok;
    if (Ok) std::filesystem::rename(Tmp, Path, Error);
    if (!Ok || Error) {
        std::filesystem::remove(Tmp, Error);
        return false;
    }
    return true;
}

bool WriteFileAtomic(const std::filesystem::path& Path, const std::filesystem::path& Tmp, std::string_view Content) {
    return WriteFileAtomic(Path, Tmp, Content.data(), Content.size());
}

bool WriteFileAtomic(const std::filesystem::path& Path, const void* Data, size_t Size) {
    return WriteFileAtomic(Path, std::filesystem::path(Path.string() + ".tmp"), Data, Size);
}

bool WriteFileAtomic(const std::filesystem::path& Path, std::string_view Content) {
    return WriteFileAtomic(Path, Content.data(), Content.size());
}

bool GetEnvFlag(const char* Name, bool Fallback) {
    const std::string Value = ToLower(Trim(Utils::GetEnv(Name)));
    if (Value.empty()) return Fallback;
    return Value == "1" || Value == "true" || Value == "on" || Value == "yes";
}

bool GetEnvFlag(std::initializer_list<const char*> Names, bool Fallback) {
    const std::string Value = ToLower(Trim(Utils::GetEnv(Names)));
    if (Value.empty()) return Fallback;
    return Value == "1" || Value == "true" || Value == "on" || Value == "yes";
}

} // namespace SplatPortEngine::Utils
