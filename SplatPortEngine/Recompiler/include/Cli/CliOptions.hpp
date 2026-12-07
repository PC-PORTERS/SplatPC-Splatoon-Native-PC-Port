#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace SplatPortEngine::Recompiler::Cli {

enum class Command {
    Recompile,
    Inspect,
    DumpRelocs,
    ListSymbols,
    ListSections,
    Disassemble,
    ListExports,
    ListImports,
    Audit,
    Analyze,
    Manifest,
    Help,
    Version,
};

struct CliOptions {
    Command CommandKind{Command::Recompile};
    std::filesystem::path RpxPath;
    std::vector<std::filesystem::path> RplPaths;
    std::filesystem::path OutputDir{"output"};
    std::optional<std::filesystem::path> ConfigPath;

    bool ShowHeaders{false};
    bool ShowSections{false};
    bool ShowSegments{false};

    std::optional<uint32_t> DisasmStart;
    std::optional<uint32_t> DisasmEnd;
    std::optional<std::string> DisasmFunction;

    bool ShowImports{true};
    bool ShowExports{true};
    bool ShowSynthetic{false};

    bool Verbose{false};
    bool Color{true};
    bool NoCodegen{false};
    bool DiscoverReferencedEntries{false};
    std::string HintsFile;
    std::string AnalyzerEntriesFile;
    std::optional<uint32_t> FunctionsPerFile;
    std::string HooksFile;

    std::filesystem::path ManifestPath;
    std::vector<std::filesystem::path> ManifestDirs;
    std::filesystem::path ManifestEmitDir;
    std::string ManifestAction;
    bool AllowImageMismatch{false};
};

std::optional<CliOptions> ParseOptions(int Argc, char** Argv);
void PrintUsage(const char* Prog);
void PrintVersion();

} // namespace SplatPortEngine::Recompiler::Cli
