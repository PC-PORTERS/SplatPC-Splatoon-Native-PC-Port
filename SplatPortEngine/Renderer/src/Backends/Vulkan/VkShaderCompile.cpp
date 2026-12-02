#include "Backends/Vulkan/VkShaderDetail.hpp"
#include "Backends/Vulkan/SpirvCompiler.hpp"
#include "Utils.hpp"
#include "Utils/Binary.hpp"

#include <cstdio>
#include <filesystem>
#include <fstream>

namespace SplatPortEngine::Renderer::Vulkan {

namespace Detail {

inline constexpr uint32_t CacheRevision = 2u;
inline constexpr uint64_t MagicHeader = (0x52425350ull << 32) | CacheRevision; // "RBSP" | revision

std::string GlobalCacheDir;
std::atomic<uint64_t> CompileCount{0};
std::atomic<uint64_t> DiskHitCount{0};

ShaderModuleKey MakeModuleKey(VkShaderStageFlagBits Stage, const std::string& Source) {
    ShaderModuleKey Key;
    Key.A = Utils::Fnv1a64Basis ^ (uint64_t(Stage) << 32) ^ CacheRevision;
    // Byte-swapped FNV-1a offset basis used as independent second 64-bit hash lane.
    Key.B = 0x84222325CBF29CE4ull + CacheRevision;
    Key.Size = Source.size();
    Key.Stage = static_cast<uint32_t>(Stage);

    auto Feed = [&](uint8_t Byte) {
        Key.A = (Key.A ^ Byte) * Utils::Fnv1a64Prime;
        Key.B = (Key.B ^ Byte) * Utils::Fnv1a64Prime;
    };
    for (unsigned I = 0u; I < 8u; ++I) Feed(static_cast<uint8_t>(Key.Size >> (I * 8u)));
    for (unsigned char Byte : Source) Feed(Byte);
    return Key;
}

std::string SpirvDiskPath(const ShaderModuleKey& Key) {
    char Name[64];
    std::snprintf(Name, sizeof(Name), "%016llx%016llx.spv", static_cast<unsigned long long>(Key.A),
                  static_cast<unsigned long long>(Key.B));
    return (std::filesystem::path(GlobalCacheDir) / "spirv" / Name).string();
}

bool LoadSpirvFromDisk(const std::string& Path, size_t SourceSize, std::vector<uint32_t>& OutSpirv) {
    std::ifstream File(Path, std::ios::binary | std::ios::ate);
    if (!File) return false;
    const auto Bytes = File.tellg();
    File.seekg(0, std::ios::beg);
    uint64_t Header[2]{};
    if (!File.read(reinterpret_cast<char*>(Header), sizeof(Header))) return false;
    if (Header[0] != MagicHeader || Header[1] == 0u || (Header[1] >> 32) != SourceSize) return false;

    const auto Words = static_cast<uint32_t>(Header[1]);
    if (Bytes < 0 || static_cast<uint64_t>(Bytes) != sizeof(Header) + uint64_t(Words) * 4u) return false;

    OutSpirv.resize(Words);
    if (!File.read(reinterpret_cast<char*>(OutSpirv.data()), std::streamsize(OutSpirv.size() * 4u))) return false;
    return !OutSpirv.empty() && OutSpirv[0] == 0x07230203u;
}

void StoreSpirvToDisk(const std::string& Path, size_t SourceSize, const std::vector<uint32_t>& Spirv) {
    std::error_code Error;
    const std::string TempPath = Path + ".tmp";
    {
        std::ofstream File(TempPath, std::ios::binary | std::ios::trunc);
        if (!File) return;
        const uint64_t Header[2] = {MagicHeader, (uint64_t(SourceSize) << 32) | Spirv.size()};
        File.write(reinterpret_cast<const char*>(Header), sizeof(Header));
        File.write(reinterpret_cast<const char*>(Spirv.data()), std::streamsize(Spirv.size() * 4u));
        File.close();
        if (!File) return;
    }
    std::filesystem::rename(TempPath, Path, Error);
}

bool CompileGlslCached(VkShaderStageFlagBits Stage, const std::string& Source, const ShaderModuleKey& Key,
                       std::vector<uint32_t>& OutSpirv, std::string* OutLog) {
    const std::string Path = GlobalCacheDir.empty() ? std::string() : SpirvDiskPath(Key);
    if (!Path.empty() && LoadSpirvFromDisk(Path, Source.size(), OutSpirv)) {
        ++DiskHitCount;
        return true;
    }

    SpirvCompileResult Fresh = CompileGlslToSpirv(Stage, Source);
    ++CompileCount;
    if (!Fresh.Ok) {
        if (OutLog) *OutLog = Fresh.Log;
        return false;
    }
    OutSpirv = std::move(Fresh.Words);
    if (!Path.empty()) StoreSpirvToDisk(Path, Source.size(), OutSpirv);
    return true;
}

} // namespace Detail

void SetShaderCacheDir(const std::string& Directory) {
    Detail::GlobalCacheDir = Directory;
    if (!Directory.empty()) {
        std::error_code Ignored;
        std::filesystem::create_directories(std::filesystem::path(Directory) / "spirv", Ignored);
    }
}

const std::string& GetShaderCacheDir() {
    return Detail::GlobalCacheDir;
}

bool CompileGlslToSpirv(VkShaderStageFlagBits Stage, const std::string& Source, std::vector<uint32_t>& OutSpirv,
                        std::string* OutLog) {
    const auto Key = Detail::GlobalCacheDir.empty() ? Detail::ShaderModuleKey{} : Detail::MakeModuleKey(Stage, Source);
    return Detail::CompileGlslCached(Stage, Source, Key, OutSpirv, OutLog);
}

uint64_t GetShaderCompileCount() {
    return Detail::CompileCount.load();
}

uint64_t GetShaderDiskHits() {
    return Detail::DiskHitCount.load();
}

} // namespace SplatPortEngine::Renderer::Vulkan
