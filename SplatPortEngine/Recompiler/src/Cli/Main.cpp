#include "Analysis/CfgBuilder.hpp"
#include "Analysis/FunctionDiscovery.hpp"
#include "Cli/Audit.hpp"
#include "Cli/CliOptions.hpp"
#include "Cli/ManifestCmd.hpp"
#include "Codegen/CppEmitter.hpp"
#include "Codegen/Naming.hpp"
#include "Core/Linker.hpp"
#include "Core/RplLoader.hpp"
#include "Core/RpxLoader.hpp"
#include "Ir/IrOptimizer.hpp"
#include "Manifest/ManifestParser.hpp"
#include "Patches/ManifestPatches.hpp"
#include "Utils.hpp"
#include "Utils/ProgressReporter.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <memory>

int main(int Argc, char** Argv) {
    using namespace SplatPortEngine;
    using namespace SplatPortEngine::Recompiler;

    const auto Opts = Cli::ParseOptions(Argc, Argv);
    if (!Opts) return EXIT_FAILURE;

    if (Opts->Verbose) Utils::Logger::SetLevel(Utils::LogLevel::Debug);
    Utils::Logger::SetColorEnabled(Opts->Color);

    if (Opts->CommandKind == Cli::Command::Manifest) return Cli::RunManifestCommand(*Opts, Argv[0]);

    Core::Rpx::RpxLoader RpxLoader;
    auto RpxOpt = RpxLoader.Load(Opts->RpxPath);
    if (!RpxOpt) {
        SplatPortEngine::Utils::TraceLog(SplatPortEngine::Utils::LogLevel::Error, "Recompiler",
                                         "Failed to load RPX: %s (%s)", Opts->RpxPath.string().c_str(),
                                         std::string(RpxLoader.LastError()).c_str());
        return EXIT_FAILURE;
    }
    auto& Rpx = *RpxOpt;

    Core::Linker::Linker Linker;
    Core::Rpl::RplLoader RplLoader;
    for (const auto& RplPath : Opts->RplPaths) {
        auto RplOpt = RplLoader.Load(RplPath);
        if (!RplOpt) {
            SplatPortEngine::Utils::TraceLog(SplatPortEngine::Utils::LogLevel::Warning, "Linker",
                                             "Failed to load RPL: %s", RplPath.string().c_str());
            continue;
        }
        Linker.AddRpl(std::make_shared<Core::Rpl::RplModule>(std::move(*RplOpt)));
    }
    if (!Opts->RplPaths.empty() && !Linker.Link(Rpx)) return EXIT_FAILURE;

    if (const int Rc = Cli::HandleInspectCommands(*Opts, Rpx); Rc >= 0) return Rc;
    if (Opts->NoCodegen) return EXIT_SUCCESS;

    SplatPortEngine::Utils::TraceLog(SplatPortEngine::Utils::LogLevel::Info, "Recompiler",
                                     "Loaded RPX %s (%zu sections, %zu symbols)", Rpx.Name.c_str(), Rpx.Sections.size(),
                                     Rpx.Symbols.size());

    std::string ManifestPath;
    auto ManifestOpt = Cli::LoadManifestForCli(*Opts, Argv[0], &ManifestPath);
    if (!ManifestOpt) return EXIT_FAILURE;
    auto& ManifestDoc = *ManifestOpt;

    if (!Manifest::VerifyHashes(ManifestDoc)) {
        for (const auto& E : ManifestDoc.Errors)
            SplatPortEngine::Utils::TraceLog(SplatPortEngine::Utils::LogLevel::Error, "Manifest", "%s", E.c_str());
        SplatPortEngine::Utils::TraceLog(SplatPortEngine::Utils::LogLevel::Error, "Manifest",
                                         "%s was modified without resealing", ManifestPath.c_str());
        return EXIT_FAILURE;
    }

    std::vector<std::string> Problems;
    if (!Manifest::VerifyImage(ManifestDoc, Opts->RpxPath.string(), Problems)) {
        for (const auto& P : Problems)
            SplatPortEngine::Utils::TraceLog(SplatPortEngine::Utils::LogLevel::Error, "Manifest", "%s", P.c_str());
        if (!Opts->AllowImageMismatch) {
            SplatPortEngine::Utils::TraceLog(SplatPortEngine::Utils::LogLevel::Error, "Manifest",
                                             "%s does not describe %s (pass --allow-image-mismatch to continue)",
                                             ManifestPath.c_str(), Opts->RpxPath.string().c_str());
            return EXIT_FAILURE;
        }
        SplatPortEngine::Utils::TraceLog(SplatPortEngine::Utils::LogLevel::Warning, "Manifest",
                                         "Continuing despite identity mismatch");
    }

    std::vector<std::string> PatchErrors;
    if (!Patches::Apply(ManifestDoc, Rpx, PatchErrors)) {
        for (const auto& E : PatchErrors)
            SplatPortEngine::Utils::TraceLog(SplatPortEngine::Utils::LogLevel::Error, "Patches", "%s", E.c_str());
        return EXIT_FAILURE;
    }

    Analysis::DiscoveryConfig DiscCfg;
    DiscCfg.DiscoverReferencedEntries = Opts->DiscoverReferencedEntries;
    Cli::AuditInventory Audit;
    if (Opts->CommandKind == Cli::Command::Audit) {
        DiscCfg.FrameAuditCallback = [&](const auto& Finding) { Audit.AddFrame(Finding); };
        DiscCfg.ThunkAuditCallback = [&](const auto& Finding) { Audit.AddThunk(Finding); };
    }
    if (!Opts->AnalyzerEntriesFile.empty() &&
        !Cli::LoadAnalyzerEntries(Opts->AnalyzerEntriesFile, DiscCfg.AnalyzerEntries, Opts->Verbose))
        return EXIT_FAILURE;

    for (const auto& Entry : ManifestDoc.Entries) {
        if (Entry.Corroborate) DiscCfg.AnalyzerEntries.insert(Entry.Address);
    }

    Analysis::FunctionDiscovery Discovery(Rpx, Linker, DiscCfg);
    for (const auto& Entry : ManifestDoc.Entries) {
        if (!Entry.Corroborate) Discovery.AddHint({Entry.Address, {}, Entry.Force});
    }

    if (!Opts->HintsFile.empty()) {
        std::ifstream Hints(Opts->HintsFile);
        if (!Hints) {
            SplatPortEngine::Utils::TraceLog(SplatPortEngine::Utils::LogLevel::Error, "Recompiler",
                                             "Cannot read hints file %s", Opts->HintsFile.c_str());
            return EXIT_FAILURE;
        }
        for (std::string Line; std::getline(Hints, Line);) {
            if (Line.empty() || Line[0] == '#') continue;
            Discovery.AddHint({static_cast<uint32_t>(std::stoul(Line, nullptr, 16)), {}, true});
        }
    }

    SplatPortEngine::Utils::TraceLog(SplatPortEngine::Utils::LogLevel::Info, "Discovery",
                                     "Discovering functions in %s...", Rpx.Name.c_str());
    const auto Boundaries = Discovery.Discover();
    SplatPortEngine::Utils::TraceLog(SplatPortEngine::Utils::LogLevel::Info, "Discovery", "Discovered %zu functions",
                                     Boundaries.size());
    if (Opts->Verbose) {
        SplatPortEngine::Utils::TraceLog(SplatPortEngine::Utils::LogLevel::Info, "Discovery",
                                         "Found %zu functions (pre=%u, post=%u, relocs=%u, tails=%u, thunks=%u)",
                                         Boundaries.size(), Discovery.Stats().PreStackPrologues,
                                         Discovery.Stats().PostStackPrologues, Discovery.Stats().FromCodePtrRelocs,
                                         Discovery.Stats().FromTailCallbacks, Discovery.Stats().FromBackwardLeafThunks);
    }

    Analysis::CfgBuilder CfgBuilder(Rpx);
    Ir::IrModule IrMod;
    IrMod.Name = Rpx.Name;
    IrMod.IsRpx = true;

    uint32_t BuiltOk = 0, BuiltFail = 0;
    std::atomic<size_t> BuiltCount{0};
    {
        Utils::ProgressReporter CfgProgress("CFG", "Lifting & optimizing IR", BuiltCount, Boundaries.size(),
                                            std::chrono::seconds(1));
        for (const auto& Boundary : Boundaries) {
            if (auto Func = CfgBuilder.Build(Boundary.Start, Boundary.Name)) {
                Ir::OptimizeFunction(*Func);
                IrMod.Functions.push_back(std::move(*Func));
                ++BuiltOk;
            } else {
                ++BuiltFail;
            }
            BuiltCount.fetch_add(1u, std::memory_order_relaxed);
        }
        CfgProgress.Stop();
    }
    if (Opts->Verbose)
        SplatPortEngine::Utils::TraceLog(SplatPortEngine::Utils::LogLevel::Info, "CFG",
                                         "Built %u functions (%u failed)", BuiltOk, BuiltFail);

    if (Opts->CommandKind == Cli::Command::Audit)
        return Audit.Write(Rpx, IrMod, CfgBuilder, Opts->OutputDir) ? EXIT_SUCCESS : EXIT_FAILURE;
    if (Opts->CommandKind == Cli::Command::Analyze) {
        SplatPortEngine::Utils::TraceLog(SplatPortEngine::Utils::LogLevel::Info, "Analyze",
                                         "Discovered %zu candidates, built %u (%u failed), entry %s", Boundaries.size(),
                                         BuiltOk, BuiltFail, Utils::FormatHex32(Rpx.EntryPoint).c_str());
        return EXIT_SUCCESS;
    }

    for (const auto& Sym : Rpx.Symbols) {
        if (Sym.Address != 0 && !Sym.Name.empty()) IrMod.AddSymbol(Sym.Address, Sym.Name);
    }
    for (const auto& Exp : Rpx.Exports) {
        if (Exp.Address != 0 && !Exp.Name.empty()) {
            IrMod.AddSymbol(Exp.Address, Exp.Name);
            IrMod.Exports[Exp.Name] = Exp.Address;
        }
    }
    for (const auto& Sec : Rpx.Sections) {
        if (!Sec.IsAllocated() || Sec.IsExecutable() || Sec.Data.empty()) continue;
        IrMod.DataSections.push_back({Sec.Name, Sec.Address, Sec.Data, !Sec.IsWritable(), false});
    }

    Codegen::NamingContext Names(Rpx.Name);
    Codegen::EmitConfig EmitCfg;
    if (Opts->FunctionsPerFile.has_value()) EmitCfg.FunctionsPerFile = *Opts->FunctionsPerFile;
    EmitCfg.Hooked.insert(ManifestDoc.Hooks.begin(), ManifestDoc.Hooks.end());

    if (!Opts->HooksFile.empty() && !Cli::LoadExtraHooks(Opts->HooksFile, EmitCfg.Hooked)) return EXIT_FAILURE;

    for (uint32_t Addr : EmitCfg.Hooked) {
        if (std::none_of(IrMod.Functions.begin(), IrMod.Functions.end(),
                         [&](const auto& F) { return F.EntryAddr == Addr; })) {
            SplatPortEngine::Utils::TraceLog(SplatPortEngine::Utils::LogLevel::Error, "Codegen",
                                             "Hook address %s is not a discovered function entry",
                                             Utils::FormatHex32(Addr).c_str());
            return EXIT_FAILURE;
        }
    }
    if (!EmitCfg.Hooked.empty())
        SplatPortEngine::Utils::TraceLog(SplatPortEngine::Utils::LogLevel::Info, "Codegen", "Hook wrappers: %zu",
                                         EmitCfg.Hooked.size());

    Codegen::CppEmitter Emitter(IrMod, Rpx, Linker, std::move(Names), EmitCfg);
    if (!Emitter.Emit(Opts->OutputDir)) {
        SplatPortEngine::Utils::TraceLog(SplatPortEngine::Utils::LogLevel::Error, "Codegen",
                                         "Code generation failed: %s", std::string(Emitter.LastError()).c_str());
        return EXIT_FAILURE;
    }

    SplatPortEngine::Utils::TraceLog(SplatPortEngine::Utils::LogLevel::Info, "Recompiler", "Done. Output written to %s",
                                     Opts->OutputDir.string().c_str());
    return EXIT_SUCCESS;
}
