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
std::string SpirvDir;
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
    std::string Path;
    Path.reserve(SpirvDir.size() + 1u + sizeof(Name));
    Path += SpirvDir;
    Path += '/';
    Path += Name;
    return Path;
}

bool LoadSpirvFromDisk(const std::string& Path, size_t SourceSize, std::vector<uint32_t>& OutSpirv) {
    std::vector<uint8_t> Raw;
    if (!Utils::ReadFileBytes(Path, Raw) || Raw.size() < sizeof(uint64_t) * 2u) return false;
    uint64_t Header[2]{};
    std::memcpy(Header, Raw.data(), sizeof(Header));
    if (Header[0] != MagicHeader || Header[1] == 0u || (Header[1] >> 32) != SourceSize) return false;
    const uint32_t Words = static_cast<uint32_t>(Header[1]);
    if (Raw.size() != sizeof(Header) + uint64_t(Words) * 4u || Words == 0u) return false;
    OutSpirv.resize(Words);
    std::memcpy(OutSpirv.data(), Raw.data() + sizeof(Header), uint64_t(Words) * 4u);
    if (OutSpirv[0] != 0x07230203u) {
        OutSpirv.clear();
        return false;
    }
    return true;
}

void StoreSpirvToDisk(const std::string& Path, size_t SourceSize, const std::vector<uint32_t>& Spirv) {
    const uint64_t Header[2] = {MagicHeader, (uint64_t(SourceSize) << 32) | Spirv.size()};
    std::vector<uint8_t> Bytes(sizeof(Header) + Spirv.size() * sizeof(uint32_t));
    std::memcpy(Bytes.data(), Header, sizeof(Header));
    if (!Spirv.empty()) {
        std::memcpy(Bytes.data() + sizeof(Header), Spirv.data(), Spirv.size() * sizeof(uint32_t));
    }
    Utils::WriteFileAtomic(Path, Bytes.data(), Bytes.size());
}

bool LoadCachedSpirv(const ShaderModuleKey& Key, std::vector<uint32_t>& OutSpirv) {
    if (GlobalCacheDir.empty() || Key.Size == 0u || Key.Stage == 0u) return false;
    const std::string Path = SpirvDiskPath(Key);
    if (!LoadSpirvFromDisk(Path, Key.Size, OutSpirv)) return false;
    ++DiskHitCount;
    return true;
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

ShaderModuleKey ComputeShaderModuleKey(VkShaderStageFlagBits Stage, const std::string& Source) {
    return Detail::MakeModuleKey(Stage, Source);
}

bool HasCachedSpirvOnDisk(const ShaderModuleKey& Key) {
    if (Detail::GlobalCacheDir.empty() || Key.Size == 0u || Key.Stage == 0u) return false;
    std::error_code Error;
    return std::filesystem::is_regular_file(Detail::SpirvDiskPath(Key), Error) && !Error;
}

void SetShaderCacheDir(const std::string& Directory) {
    Detail::GlobalCacheDir = Directory;
    Detail::SpirvDir.clear();
    if (!Directory.empty()) {
        Detail::SpirvDir = Directory + "/spirv";
        std::error_code Ignored;
        std::filesystem::create_directories(Detail::SpirvDir, Ignored);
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
