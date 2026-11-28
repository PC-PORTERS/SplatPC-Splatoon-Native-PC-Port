#include "Gx2/TexturePack.hpp"
#include "Utils.hpp"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace SplatPortEngine::Renderer::Gx2::TexturePack {

namespace Detail {

const std::string& DumpDir() {
    static const std::string Dir = [] {
        std::string Val = Utils::GetEnv("SPLAT_TEXTURE_DUMP");
        if (Val.empty()) Val = Utils::GetEnv("RBREW_TEXTURE_DUMP");
        return Val;
    }();
    return Dir;
}

uint32_t ToDxgiFormat(VkFormat Format) {
    switch (Format) {
    case VK_FORMAT_BC1_RGBA_UNORM_BLOCK:
    case VK_FORMAT_BC1_RGB_UNORM_BLOCK: return 71u;
    case VK_FORMAT_BC1_RGBA_SRGB_BLOCK:
    case VK_FORMAT_BC1_RGB_SRGB_BLOCK: return 72u;
    case VK_FORMAT_BC2_UNORM_BLOCK: return 74u;
    case VK_FORMAT_BC2_SRGB_BLOCK: return 75u;
    case VK_FORMAT_BC3_UNORM_BLOCK: return 77u;
    case VK_FORMAT_BC3_SRGB_BLOCK: return 78u;
    case VK_FORMAT_BC4_UNORM_BLOCK: return 80u;
    case VK_FORMAT_BC4_SNORM_BLOCK: return 81u;
    case VK_FORMAT_BC5_UNORM_BLOCK: return 83u;
    case VK_FORMAT_BC5_SNORM_BLOCK: return 84u;
    case VK_FORMAT_R8G8B8A8_UNORM: return 28u;
    case VK_FORMAT_R8G8B8A8_SRGB: return 29u;
    default: return 0u;
    }
}

struct PackIndex {
    std::filesystem::path Dir;
    std::unordered_map<uint64_t, std::filesystem::path> Files;
};

const PackIndex& ActivePack() {
    static const PackIndex Pack = [] {
        PackIndex Out;
        std::string EnvVal = Utils::GetEnv("SPLAT_TEXTURE_PACK");
        if (EnvVal.empty()) EnvVal = Utils::GetEnv("RBREW_TEXTURE_PACK");
        if (!EnvVal.empty()) {
            Out.Dir = EnvVal;
        } else {
#if defined(_WIN32)
            wchar_t Exe[32768]{};
            if (GetModuleFileNameW(nullptr, Exe, 32768)) {
                Out.Dir = std::filesystem::path(Exe).parent_path() / "textures";
            }
#elif defined(__linux__)
            std::error_code Error;
            const auto Exe = std::filesystem::read_symlink("/proc/self/exe", Error);
            Out.Dir = Error ? std::filesystem::path("textures") : Exe.parent_path() / "textures";
#else
            Out.Dir = "textures";
#endif
        }
        std::error_code Error;
        if (!std::filesystem::is_directory(Out.Dir, Error)) return Out;
        for (const auto& Entry : std::filesystem::directory_iterator(Out.Dir, Error)) {
            if (!Entry.is_regular_file(Error) || Entry.path().extension() != ".dds") continue;
            const std::string Stem = Entry.path().stem().string();
            if (Stem.size() != 16u) continue;
            char* End = nullptr;
            const uint64_t Hash = std::strtoull(Stem.c_str(), &End, 16);
            if (End && *End == '\0') Out.Files.emplace(Hash, Entry.path());
        }
        if (!Out.Files.empty()) {
            Utils::TraceLog(Utils::LogLevel::Info, "texpack", "%zu replacement textures in %s", Out.Files.size(),
                            Out.Dir.string().c_str());
        }
        return Out;
    }();
    return Pack;
}

} // namespace Detail

bool Dumping() {
    return !Detail::DumpDir().empty();
}

void Dump(uint64_t Hash, VkFormat Format, uint32_t Width, uint32_t Height, const uint8_t* Level0, size_t Bytes) {
    if (!Dumping() || !Level0 || Width < 32u || Height < 32u) return;
    const uint32_t Dx = Detail::ToDxgiFormat(Format);
    if (Dx == 0u) return;

    static std::mutex Mutex;
    static std::unordered_set<uint64_t> Written;
    {
        std::lock_guard Lock(Mutex);
        if (!Written.insert(Hash).second) return;
    }

    std::error_code Error;
    std::filesystem::create_directories(Detail::DumpDir(), Error);
    char Name[32];
    std::snprintf(Name, sizeof(Name), "%016llx.dds", static_cast<unsigned long long>(Hash));
    const auto Path = std::filesystem::path(Detail::DumpDir()) / Name;
    if (std::filesystem::exists(Path, Error)) return;

    std::FILE* File = std::fopen(Path.string().c_str(), "wb");
    if (!File) return;

    const bool Block = Dx != 28u && Dx != 29u;
    uint32_t Header[31]{};
    Header[0] = 124u;
    Header[1] = 0x1u | 0x2u | 0x4u | 0x1000u | (Block ? 0x80000u : 0x8u);
    Header[2] = Height;
    Header[3] = Width;
    Header[4] = Block ? static_cast<uint32_t>(Bytes) : Width * 4u;
    Header[6] = 1u;
    Header[18] = 32u;
    Header[19] = 0x4u;
    std::memcpy(&Header[20], "DX10", 4);
    Header[26] = 0x1000u;

    const uint32_t Dx10[5] = {Dx, 3u, 0u, 1u, 0u};
    std::fwrite("DDS ", 1, 4, File);
    std::fwrite(Header, 4, 31, File);
    std::fwrite(Dx10, 4, 5, File);
    std::fwrite(Level0, 1, Bytes, File);
    std::fclose(File);
}

bool Replacing() {
    return !Detail::ActivePack().Files.empty();
}

bool Replacement(uint64_t Hash, VkFormat Format, uint32_t Width, uint32_t Height, size_t Bytes,
                 std::vector<uint8_t>& OutLevel0) {
    const auto& Pack = Detail::ActivePack();
    const auto It = Pack.Files.find(Hash);
    if (It == Pack.Files.end()) return false;

    std::FILE* File = std::fopen(It->second.string().c_str(), "rb");
    if (!File) return false;

    uint32_t Header[37]{};
    const bool ReadOk = std::fread(Header, 4, 37, File) == 37u;
    bool Ok = ReadOk && std::memcmp(Header, "DDS ", 4) == 0 && Header[3] == Height && Header[4] == Width &&
              std::memcmp(&Header[21], "DX10", 4) == 0 && Header[32] == Detail::ToDxgiFormat(Format);
    if (Ok) {
        OutLevel0.resize(Bytes);
        Ok = std::fread(OutLevel0.data(), 1, Bytes, File) == Bytes;
    }
    std::fclose(File);

    static std::atomic<int> WarnCount{0};
    if (!Ok && WarnCount.fetch_add(1) < 8) {
        Utils::TraceLog(Utils::LogLevel::Warning, "texpack", "%016llx: format or size mismatch (%ux%u)",
                        static_cast<unsigned long long>(Hash), Width, Height);
    }
    return Ok;
}

bool HdReplacement(uint64_t Hash, VkFormat Format, uint32_t Width, uint32_t Height, HdTexture& OutTexture) {
    const auto& Pack = Detail::ActivePack();
    const auto It = Pack.Files.find(Hash);
    if (It == Pack.Files.end()) return false;

    std::FILE* File = std::fopen(It->second.string().c_str(), "rb");
    if (!File) return false;

    uint32_t Header[37]{};
    bool Ok = std::fread(Header, 4, 37, File) == 37u && std::memcmp(Header, "DDS ", 4) == 0 && Header[1] == 124u &&
              Header[19] == 32u && std::memcmp(&Header[21], "DX10", 4) == 0 && Header[33] == 3u && Header[34] == 0u &&
              Header[35] == 1u;

    const uint32_t GameDxgi = Detail::ToDxgiFormat(Format);
    const bool Srgb = GameDxgi == 72u || GameDxgi == 75u || GameDxgi == 78u || GameDxgi == 29u;
    const bool ColorBlock =
        GameDxgi == 71u || GameDxgi == 72u || GameDxgi == 74u || GameDxgi == 75u || GameDxgi == 77u || GameDxgi == 78u;
    OutTexture.Format = Format;
    if (Ok && Header[32] != GameDxgi) {
        if (ColorBlock && Header[32] == (Srgb ? 29u : 28u))
            OutTexture.Format = Srgb ? VK_FORMAT_R8G8B8A8_SRGB : VK_FORMAT_R8G8B8A8_UNORM;
        else
            Ok = false;
    }

    const uint32_t H = Header[3];
    const uint32_t W = Header[4];
    uint32_t Scale = 0u;
    for (uint32_t K : {2u, 4u, 8u}) {
        if (W == uint64_t(Width) * K && H == uint64_t(Height) * K) Scale = K;
    }
    uint32_t MaxLevels = 1u;
    for (uint32_t S = std::max(W, H); S > 1u; S >>= 1) ++MaxLevels;
    Ok = Ok && GameDxgi != 0u && Scale != 0u && W <= 16384u && H <= 16384u && Header[7] <= MaxLevels;

    if (Ok) {
        const uint32_t Dx = Header[32];
        const bool Block = Dx != 28u && Dx != 29u;
        const uint32_t BlockBytes = (Dx == 71u || Dx == 72u || Dx == 80u || Dx == 81u) ? 8u : 16u;
        const uint32_t Levels = std::max(1u, Header[7]);
        OutTexture.Width = W;
        OutTexture.Height = H;
        OutTexture.Levels.clear();
        for (uint32_t Level = 0u; Level < Levels; ++Level) {
            const uint32_t Lw = std::max(1u, W >> Level);
            const uint32_t Lh = std::max(1u, H >> Level);
            const size_t Bytes = Block ? size_t((Lw + 3u) / 4u) * ((Lh + 3u) / 4u) * BlockBytes : size_t(Lw) * Lh * 4u;
            std::vector<uint8_t> Data(Bytes);
            if (std::fread(Data.data(), 1, Bytes, File) != Bytes) {
                Ok = false;
                break;
            }
            OutTexture.Levels.push_back(std::move(Data));
        }
    }
    std::fclose(File);
    if (!Ok) OutTexture = HdTexture{};
    return Ok && !OutTexture.Levels.empty();
}

} // namespace SplatPortEngine::Renderer::Gx2::TexturePack
