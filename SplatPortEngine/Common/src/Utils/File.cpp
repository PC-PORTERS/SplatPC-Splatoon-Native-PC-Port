#include "Utils.hpp"

#include <cstdlib>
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

std::string GetEnv(const char* Name, std::string_view Fallback) {
    if (!Name || !*Name) return std::string(Fallback);
    const char* Value = std::getenv(Name);
    if (!Value || !*Value) return std::string(Fallback);
    return std::string(Value);
}

bool GetEnvFlag(const char* Name, bool Fallback) {
    const std::string Value = ToLower(Trim(GetEnv(Name)));
    if (Value.empty()) return Fallback;
    return Value == "1" || Value == "true" || Value == "on" || Value == "yes";
}

} // namespace SplatPortEngine::Utils
