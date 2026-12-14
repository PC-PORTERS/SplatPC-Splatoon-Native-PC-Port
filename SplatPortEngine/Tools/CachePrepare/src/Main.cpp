#include "Collector.hpp"
#include "Utils.hpp"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace SplatPortEngine::Tools::CachePrepare {

namespace Fs = std::filesystem;

namespace Detail {

int RunLegacyPrepare(const char* PackArg, const char* CacheDir, const char* RejectedArg) {
    Renderer::Vulkan::SetShaderCacheDir(CacheDir);
    std::vector<uint8_t> Data;
    if (!ReadFileBytes(PackArg, Data)) return 2;

    size_t Pos = 0u;
    auto ReadU32 = [&]() {
        if (Pos + 4u > Data.size()) throw std::runtime_error("truncated pack");
        uint32_t V = 0u;
        std::memcpy(&V, Data.data() + Pos, 4u);
        Pos += 4u;
        return V;
    };

    try {
        if (ReadU32() != TranslationPackMagic || ReadU32() != TranslationPackVersion) return 3;
        const uint32_t Keys = ReadU32();
        const uint32_t Bodies = ReadU32();
        Pos += size_t(Keys) * 12u;
        std::vector<uint32_t> Sizes;
        Sizes.reserve(Bodies);
        for (uint32_t I = 0u; I < Bodies; ++I) Sizes.push_back(ReadU32());

        std::map<std::pair<unsigned, std::string>, bool> Unique;
        std::ofstream Rejected(RejectedArg);
        if (!Rejected) return 8;

        unsigned Compiled = 0u;
        unsigned Failed = 0u;
        unsigned BodyIndex = 0u;
        for (uint32_t Size : Sizes) {
            const size_t End = Pos + Size;
            if (End > Data.size() || Size < 28u || ReadU32() != TranslationMagic || ReadU32() != TranslationVersion) {
                return 4;
            }
            Pos += 8u;
            bool BodyValid = true;
            for (auto Stage : {VK_SHADER_STAGE_VERTEX_BIT, VK_SHADER_STAGE_FRAGMENT_BIT}) {
                const uint32_t N = ReadU32();
                if (Pos + N > End) return 5;
                std::string Source(reinterpret_cast<const char*>(Data.data() + Pos), N);
                Pos += N;
                auto [It, Inserted] = Unique.emplace(std::make_pair(unsigned(Stage), Source), false);
                if (Inserted) {
                    std::vector<uint32_t> Spirv;
                    std::string Log;
                    It->second = Renderer::Vulkan::CompileGlslToSpirv(Stage, Source, Spirv, &Log);
                    if (!It->second) {
                        ++Failed;
                        Utils::TraceLog(Utils::LogLevel::Error, "aot", "Shader failure: %s", Log.c_str());
                    } else {
                        ++Compiled;
                    }
                }
                BodyValid &= It->second;
            }
            if (!BodyValid) Rejected << BodyIndex << '\n';
            ++BodyIndex;
            Pos = End;
        }
        Utils::TraceLog(Utils::LogLevel::Info, "aot", "Unique shaders verified: %u, failed: %u", Compiled, Failed);
        return Failed != 0u ? 6 : 0;
    } catch (const std::exception& Error) {
        Utils::TraceLog(Utils::LogLevel::Error, "aot", "%s", Error.what());
        return 7;
    }
}

int RunAot(const Fs::path& RomOrContent, const Fs::path& CacheDir, AotCacheMode Mode) {
    const auto T0 = std::chrono::steady_clock::now();
    Fs::path ContentDir = RomOrContent;
    if (Fs::exists(RomOrContent / "content")) ContentDir = RomOrContent / "content";
    if (!Fs::exists(ContentDir) || !Fs::is_directory(ContentDir)) {
        Utils::TraceLog(Utils::LogLevel::Error, "aot", "Content directory not found: %s", ContentDir.string().c_str());
        return 2;
    }

    if (Mode != AotCacheMode::GlslOnly) {
        Renderer::Vulkan::SetShaderCacheDir(CacheDir.string());
    } else {
        Renderer::Vulkan::SetShaderCacheDir({});
    }
    const Fs::path TranslatedDir = CacheDir / "translated";
    AotCollector Collector(Mode);

    Utils::TraceLog(Utils::LogLevel::Info, "aot", "Harvesting existing cache in %s...", TranslatedDir.string().c_str());
    HarvestExistingCache(TranslatedDir, Collector);

    std::vector<Fs::path> ArchiveFiles;
    std::error_code Error;
    for (Fs::recursive_directory_iterator It(ContentDir, Error), End; !Error && It != End; It.increment(Error)) {
        if (!It->is_regular_file()) continue;
        const std::string Ext = It->path().extension().string();
        if (Ext == ".pack" || Ext == ".szs" || Ext == ".sarc" || Ext == ".bfres" || Ext == ".gsh" ||
            Ext == ".sharcfb" || Ext == ".ptcl") {
            ArchiveFiles.push_back(It->path());
        }
    }

    Utils::TraceLog(Utils::LogLevel::Info, "aot", "Scanning %zu Wii U content archives in %s...", ArchiveFiles.size(),
                    ContentDir.string().c_str());
    std::vector<uint8_t> FileBytes;
    std::atomic<size_t> Scanned{0u};
    {
        Utils::ProgressReporter ScanProgress("aot", "Scanning archives", Scanned, ArchiveFiles.size());
        for (const auto& ArchivePath : ArchiveFiles) {
            if (ReadFileBytes(ArchivePath, FileBytes)) {
                ProcessRomBlob(ArchivePath.filename().string(), FileBytes, Collector);
            }
            Scanned.fetch_add(1u, std::memory_order_relaxed);
        }
        ScanProgress.Stop();
    }

    Utils::TraceLog(Utils::LogLevel::Info, "aot",
                    "Extracted FSHA(models=%zu, progs=%zu), BAHS(pairs=%zu), Gfx2(pairs=%zu), migrated_v2=%zu | "
                    "translated=%zu failed=%zu (VS=%zu PS=%zu FSHA=%zu BAHS=%zu Gfx2=%zu) bodies=%zu keys=%zu",
                    Collector.Stats.FshaModels, Collector.Stats.FshaPrograms, Collector.Stats.BahsPairs,
                    Collector.Stats.Gfx2Pairs, Collector.Stats.MigratedV2, Collector.Stats.TranslatedPrograms,
                    Collector.Stats.TranslationFailures, Collector.Stats.VsFailures, Collector.Stats.PsFailures,
                    Collector.Stats.FshaFailures, Collector.Stats.BahsFailures, Collector.Stats.Gfx2Failures,
                    Collector.Bodies.size(), Collector.KeyToBody.size());

    bool SpirvOk = true;
    if (Mode != AotCacheMode::GlslOnly) {
        Utils::TraceLog(Utils::LogLevel::Info, "aot", "Compiling unique GLSL stages to SPIR-V...");
        SpirvOk = Collector.CompileAllSpirv();
        Utils::TraceLog(Utils::LogLevel::Info, "aot", "SPIR-V stages=%zu failures=%zu",
                        Collector.Stats.UniqueSpirvStages, Collector.Stats.SpirvFailures);
    } else {
        Utils::TraceLog(Utils::LogLevel::Info, "aot", "Skipping SPIR-V compilation (--glsl-only)");
    }

    if (!Collector.WriteOutputs(TranslatedDir)) {
        Utils::TraceLog(Utils::LogLevel::Error, "aot", "Failed writing AOT translation pack/warm cache to %s",
                        TranslatedDir.string().c_str());
        return 5;
    }

    const char* ModeLabel = (Mode == AotCacheMode::SpirvOnly)
                                ? "spirv-only (metadata .tl without GLSL)"
                                : (Mode == AotCacheMode::GlslOnly ? "glsl-only (GLSL .tl without SPIR-V)" : "full");
    const double Secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - T0).count();
    Utils::TraceLog(Utils::LogLevel::Info, "aot",
                    "AOT shader preparation [%s] completed in %.2f s (%zu entries & %swarm.bin)", ModeLabel, Secs,
                    Collector.KeyToBody.size(), CachePrefix);
    return SpirvOk && Collector.Stats.TranslationFailures == 0u ? 0 : 6;
}

} // namespace Detail

} // namespace SplatPortEngine::Tools::CachePrepare

int main(int Argc, char** Argv) {
    using SplatPortEngine::Tools::CachePrepare::AotCacheMode;
    bool IsAot = false;
    bool SpirvOnly = false;
    bool GlslOnly = false;
    std::vector<const char*> Positional;
    for (int I = 1; I < Argc; ++I) {
        const std::string_view Arg(Argv[I]);
        if (Arg == "--aot") {
            IsAot = true;
        } else if (Arg == "--spirv-only") {
            SpirvOnly = true;
        } else if (Arg == "--glsl-only") {
            GlslOnly = true;
        } else {
            Positional.push_back(Argv[I]);
        }
    }

    if (IsAot) {
        if (SpirvOnly && GlslOnly) {
            SplatPortEngine::Utils::TraceLog(SplatPortEngine::Utils::LogLevel::Error, "aot",
                                             "--spirv-only and --glsl-only cannot be used together");
            return 2;
        }
        if (Positional.size() != 2u) {
            SplatPortEngine::Utils::TraceLog(
                SplatPortEngine::Utils::LogLevel::Error, "aot",
                "Usage: SplatPortCachePrepare --aot [--spirv-only | --glsl-only] <rom_or_content_dir> <cache_dir>");
            return 2;
        }
        const AotCacheMode Mode =
            SpirvOnly ? AotCacheMode::SpirvOnly : (GlslOnly ? AotCacheMode::GlslOnly : AotCacheMode::Both);
        return SplatPortEngine::Tools::CachePrepare::Detail::RunAot(Positional[0], Positional[1], Mode);
    }

    if (Argc == 4 && !SpirvOnly && !GlslOnly) {
        return SplatPortEngine::Tools::CachePrepare::Detail::RunLegacyPrepare(Argv[1], Argv[2], Argv[3]);
    }
    SplatPortEngine::Utils::TraceLog(
        SplatPortEngine::Utils::LogLevel::Error, "aot",
        "Usage: SplatPortCachePrepare --aot [--spirv-only | --glsl-only] <rom_or_content_dir> <cache_dir>");
    return 2;
}
