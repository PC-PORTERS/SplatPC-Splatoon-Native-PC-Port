#include "Cli/CliOptions.hpp"
#include "Utils.hpp"

namespace SplatPortEngine::Recompiler::Cli {

void PrintUsage(const char* Prog) {
    Utils::TraceStream(Utils::LogLevel::Info, nullptr)
        << "Usage: " << Prog
        << " <command> [options]\n\n"
           "Commands:\n"
           "  recompile   Recompile an RPX to C++ (default)\n"
           "  audit       Write read-only discovery/CFG/semantics JSON inventory\n"
           "  manifest    list|verify|seal|emit|show [file]  Per-image guest data\n"
           "  inspect     Inspect binary structure\n"
           "  symbols     List symbols\n"
           "  sections    List sections\n"
           "  exports     List RPL exports\n"
           "  imports     List RPL imports\n"
           "  disasm      Disassemble a range\n"
           "  help        Show this help\n"
           "  version     Show version\n\n"
           "Options:\n"
           "  -o <dir>    Output directory (default: output)\n"
           "  -l <rpl>    Add RPL search path or file\n"
           "  -c <cfg>    Config file path\n"
           "  -v          Verbose output\n"
           "  --no-color  Disable coloured output\n"
           "  --discover-referenced-entries  Prove all address-taken entry boundaries\n"
           "  --analyzer-entries F  Additional analyzer starts merged with [entries] corroborate\n"
           "  --hooks F         Additional host-hook entries merged with [hooks] (hex per line)\n"
           "  -F, --functions-per-file N  Max functions per generated shard\n"
           "  --hints-file F    Diagnostic only: force extra entries (hex address per line)\n"
           "  --manifest F      Force this manifest instead of selecting one by RPX identity\n"
           "  --manifest-dir D  Add a directory searched for Manifest/*.manifest (repeatable)\n"
           "  --emit-dir D      Output root for 'manifest emit' (default generated/Manifest)\n"
           "  --rpx F           Image used to select and verify the manifest\n"
           "  --allow-image-mismatch  Warn instead of failing on an identity mismatch";
}

void PrintVersion() {
    Utils::TraceStream(Utils::LogLevel::Info, nullptr) << "SplatPortEngine Recompiler v0.2.0";
}

std::optional<CliOptions> ParseOptions(int Argc, char** Argv) {
    if (Argc < 2) {
        PrintUsage(Argv[0]);
        return std::nullopt;
    }

    CliOptions Opts;
    int I = 1;
    const std::string_view Cmd = Argv[I];

    if (Cmd == "recompile") {
        Opts.CommandKind = Command::Recompile;
        ++I;
    } else if (Cmd == "inspect") {
        Opts.CommandKind = Command::Inspect;
        ++I;
    } else if (Cmd == "symbols") {
        Opts.CommandKind = Command::ListSymbols;
        ++I;
    } else if (Cmd == "sections") {
        Opts.CommandKind = Command::ListSections;
        ++I;
    } else if (Cmd == "exports") {
        Opts.CommandKind = Command::ListExports;
        ++I;
    } else if (Cmd == "imports") {
        Opts.CommandKind = Command::ListImports;
        ++I;
    } else if (Cmd == "disasm") {
        Opts.CommandKind = Command::Disassemble;
        ++I;
    } else if (Cmd == "audit") {
        Opts.CommandKind = Command::Audit;
        ++I;
    } else if (Cmd == "manifest") {
        Opts.CommandKind = Command::Manifest;
        ++I;
        if (I < Argc && Argv[I][0] != '-') {
            Opts.ManifestAction = Argv[I++];
            if (I < Argc && Argv[I][0] != '-') Opts.ManifestPath = Argv[I++];
        }
    } else if (Cmd == "analyze") {
        Opts.CommandKind = Command::Analyze;
        ++I;
    } else if (Cmd == "help" || Cmd == "--help" || Cmd == "-h") {
        PrintUsage(Argv[0]);
        return std::nullopt;
    } else if (Cmd == "version" || Cmd == "--version") {
        PrintVersion();
        return std::nullopt;
    }

    for (; I < Argc; ++I) {
        const std::string_view Arg = Argv[I];
        if (Arg == "-v" || Arg == "--verbose") {
            Opts.Verbose = true;
        } else if (Arg == "--no-color") {
            Opts.Color = false;
        } else if (Arg == "--no-codegen") {
            Opts.NoCodegen = true;
        } else if (Arg == "--rpx" && I + 1 < Argc) {
            Opts.RpxPath = Argv[++I];
        } else if ((Arg == "-o" || Arg == "--output") && I + 1 < Argc) {
            Opts.OutputDir = Argv[++I];
        } else if (Arg == "-l" && I + 1 < Argc) {
            Opts.RplPaths.emplace_back(Argv[++I]);
        } else if (Arg == "-c" && I + 1 < Argc) {
            Opts.ConfigPath = Argv[++I];
        } else if (Arg == "--analyzer-entries" && I + 1 < Argc) {
            Opts.AnalyzerEntriesFile = Argv[++I];
        } else if (Arg == "--hooks" && I + 1 < Argc) {
            Opts.HooksFile = Argv[++I];
        } else if (Arg == "--hints-file" && I + 1 < Argc) {
            Opts.HintsFile = Argv[++I];
        } else if (Arg == "--discover-referenced-entries") {
            Opts.DiscoverReferencedEntries = true;
        } else if (Arg == "--manifest" && I + 1 < Argc) {
            Opts.ManifestPath = Argv[++I];
        } else if (Arg == "--manifest-dir" && I + 1 < Argc) {
            Opts.ManifestDirs.emplace_back(Argv[++I]);
        } else if (Arg == "--emit-dir" && I + 1 < Argc) {
            Opts.ManifestEmitDir = Argv[++I];
        } else if (Arg == "--allow-image-mismatch") {
            Opts.AllowImageMismatch = true;
        } else if ((Arg == "--functions-per-file" || Arg == "-F") && I + 1 < Argc) {
            Opts.FunctionsPerFile = static_cast<uint32_t>(std::stoul(Argv[++I]));
        } else if (Arg.starts_with("-")) {
            Utils::TraceLog(Utils::LogLevel::Error, "Cli", "Unknown option: %.*s", static_cast<int>(Arg.size()),
                            Arg.data());
            return std::nullopt;
        } else if (Opts.RpxPath.empty()) {
            Opts.RpxPath = Arg;
        }
    }

    return Opts;
}

} // namespace SplatPortEngine::Recompiler::Cli
