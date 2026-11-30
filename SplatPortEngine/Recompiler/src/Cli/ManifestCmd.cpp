#include "Cli/ManifestCmd.hpp"
#include "Core/RpxLoader.hpp"
#include "Manifest/ManifestEmitter.hpp"
#include "Manifest/ManifestParser.hpp"
#include "Manifest/ManifestSelector.hpp"
#include "Patches/ManifestPatches.hpp"
#include "Utils.hpp"
#include <algorithm>
#include <cstdlib>
#include <filesystem>

#include <fstream>
#include <set>

namespace SplatPortEngine::Recompiler::Cli {
namespace Detail {

static int ListManifests(const CliOptions& Opts, const char* Argv0) {
    const std::vector<std::string> Roots = ManifestRoots(Opts, Argv0);
    const std::vector<std::string> Paths = Manifest::DiscoverManifests(Roots);
    if (Paths.empty()) {
        Utils::TraceLog(Utils::LogLevel::Error, "Manifest", "No manifest found under candidate roots");
        for (const auto& Root : Roots) Utils::TraceStream(Utils::LogLevel::Error, "Manifest") << "  " << Root;
        return EXIT_FAILURE;
    }

    if (!Opts.RpxPath.empty()) {
        std::vector<std::string> Problems;
        const auto Matches = Manifest::MatchImage(Opts.RpxPath.string(), Paths, &Problems);
        for (const auto& Match : Matches) {
            const char* Status = Match.Exact() ? "MATCH" : Match.SizeOnly() ? "size-only" : "no";
            Utils::TraceStream(Utils::LogLevel::Info, nullptr)
                << Status << "  " << Match.Document.Path << "  " << Manifest::IdentitySummary(Match.Document);
        }
        for (const auto& Problem : Problems) Utils::TraceLog(Utils::LogLevel::Error, "Manifest", "%s", Problem.c_str());
        return Matches.empty() ? EXIT_FAILURE : EXIT_SUCCESS;
    }

    for (const std::string& Path : Paths) {
        std::string Error;
        const auto Parsed = Manifest::ParseFile(Path, &Error);
        if (!Parsed) {
            Utils::TraceStream(Utils::LogLevel::Info, nullptr) << "unreadable  " << Path << "  (" << Error << ")";
            continue;
        }
        Utils::TraceStream(Utils::LogLevel::Info, nullptr)
            << "candidate  " << Path << "  " << Manifest::IdentitySummary(*Parsed);
    }
    return EXIT_SUCCESS;
}

static std::optional<Manifest::ManifestDocument> ResolveBaseDoc(const Manifest::ManifestDocument& Doc,
                                                                const std::string& Path) {
    const auto It = Doc.Meta.find("extends");
    if (It == Doc.Meta.end() || It->second.empty()) return std::nullopt;
    const std::filesystem::path Candidate = std::filesystem::path(Path).parent_path() / It->second;
    std::string Err;
    return Manifest::ParseFile(Candidate.string(), &Err);
}

} // namespace Detail

std::vector<std::string> ManifestRoots(const CliOptions& Opts, const char* Argv0) {
    std::vector<std::string> Roots;
    for (const auto& Dir : Opts.ManifestDirs) Roots.push_back(Dir.string());
    if (const std::string EnvDir = Utils::GetEnv("SPLATPORT_MANIFEST_DIR"); !EnvDir.empty()) Roots.push_back(EnvDir);

    std::error_code Ec;
    auto AddAncestors = [&Roots](std::filesystem::path Directory) {
        for (int Depth = 0; Depth < 5 && !Directory.empty(); ++Depth) {
            Roots.push_back(Directory.string());
            const auto Parent = Directory.parent_path();
            if (Parent == Directory) break;
            Directory = Parent;
        }
    };
    const auto Cwd = std::filesystem::current_path(Ec);
    if (!Ec) AddAncestors(Cwd);
    if (Argv0 && *Argv0) {
        const auto Exe = std::filesystem::absolute(Argv0, Ec);
        if (!Ec) AddAncestors(Exe.parent_path());
    }

    std::sort(Roots.begin(), Roots.end());
    Roots.erase(std::unique(Roots.begin(), Roots.end()), Roots.end());
    return Roots;
}

std::optional<Manifest::ManifestDocument> LoadManifestForCli(const CliOptions& Opts, const char* Argv0,
                                                             std::string* OutPathUsed) {
    if (!Opts.ManifestPath.empty()) {
        std::string Error;
        auto Parsed = Manifest::ParseFile(Opts.ManifestPath.string(), &Error);
        if (!Parsed) {
            Utils::TraceLog(Utils::LogLevel::Error, "Manifest", "%s", Error.c_str());
            return std::nullopt;
        }
        *OutPathUsed = Opts.ManifestPath.string();
        return Parsed;
    }

    const std::vector<std::string> Roots = ManifestRoots(Opts, Argv0);
    if (!Opts.RpxPath.empty()) {
        std::string Error;
        std::vector<std::string> Notes;
        auto Selected = Manifest::SelectForImage(Opts.RpxPath.string(), Roots, &Error, &Notes);
        if (!Selected) {
            Utils::TraceLog(Utils::LogLevel::Error, "Manifest", "%s", Error.c_str());
            return std::nullopt;
        }
        if (Opts.Verbose) {
            for (const auto& Note : Notes) Utils::TraceLog(Utils::LogLevel::Info, "Manifest", "%s", Note.c_str());
        }
        *OutPathUsed = Selected->Path;
        return Selected;
    }

    const std::vector<std::string> Paths = Manifest::DiscoverManifests(Roots);
    if (Paths.size() == 1) {
        std::string Error;
        auto Parsed = Manifest::ParseFile(Paths.front(), &Error);
        if (!Parsed) {
            Utils::TraceLog(Utils::LogLevel::Error, "Manifest", "%s", Error.c_str());
            return std::nullopt;
        }
        *OutPathUsed = Paths.front();
        return Parsed;
    }
    if (Paths.empty()) {
        Utils::TraceLog(Utils::LogLevel::Error, "Manifest",
                        "No manifest found; pass --manifest <file> or --manifest-dir <directory>");
        return std::nullopt;
    }
    Utils::TraceLog(Utils::LogLevel::Error, "Manifest", "%zu manifests found; pass --manifest <file> or --rpx <image>",
                    Paths.size());
    for (const auto& P : Paths) Utils::TraceStream(Utils::LogLevel::Error, nullptr) << "  " << P;
    return std::nullopt;
}

int RunManifestCommand(const CliOptions& Opts, const char* Argv0) {
    const std::string Action = Opts.ManifestAction.empty() ? "verify" : Opts.ManifestAction;
    if (Action == "list") return Detail::ListManifests(Opts, Argv0);

    std::string Path;
    auto Parsed = LoadManifestForCli(Opts, Argv0, &Path);
    if (!Parsed) return EXIT_FAILURE;
    std::string Error;

    if (Action == "seal") {
        if (!Parsed->Errors.empty()) {
            for (const auto& E : Parsed->Errors) Utils::TraceLog(Utils::LogLevel::Error, "Manifest", "%s", E.c_str());
            return EXIT_FAILURE;
        }
        if (!Manifest::SealFile(Path, &Error)) {
            Utils::TraceLog(Utils::LogLevel::Error, "Manifest", "%s", Error.c_str());
            return EXIT_FAILURE;
        }
        const auto Resealed = Manifest::ParseFile(Path, &Error);
        if (!Resealed) {
            Utils::TraceLog(Utils::LogLevel::Error, "Manifest", "%s", Error.c_str());
            return EXIT_FAILURE;
        }
        Utils::TraceLog(Utils::LogLevel::Info, "Manifest", "Sealed %s (%zu hashed sections)", Path.c_str(),
                        Resealed->HashedSectionCount());
        return EXIT_SUCCESS;
    }

    if (Action == "emit") {
        if (!Manifest::VerifyHashes(*Parsed)) {
            for (const auto& E : Parsed->Errors) Utils::TraceLog(Utils::LogLevel::Error, "Manifest", "%s", E.c_str());
            Utils::TraceLog(Utils::LogLevel::Error, "Manifest", "Refusing to emit from an unsealed manifest");
            return EXIT_FAILURE;
        }
        const std::string Out = Opts.ManifestEmitDir.empty() ? "generated/Manifest" : Opts.ManifestEmitDir.string();
        const auto BaseDoc = Detail::ResolveBaseDoc(*Parsed, Path);
        std::vector<std::string> Written;
        if (!Manifest::EmitArtifacts(*Parsed, Out, Written, &Error, BaseDoc ? &*BaseDoc : nullptr)) {
            Utils::TraceLog(Utils::LogLevel::Error, "Manifest", "%s", Error.c_str());
            return EXIT_FAILURE;
        }
        for (const auto& File : Written) {
            Utils::TraceStream(Utils::LogLevel::Info, nullptr)
                << "Wrote " << (std::filesystem::path(Out) / File).string();
        }
        return EXIT_SUCCESS;
    }

    if (Action == "show") {
        const auto Corroborating = std::count_if(Parsed->Entries.begin(), Parsed->Entries.end(),
                                                 [](const Manifest::FunctionEntry& E) { return E.Corroborate; });
        Utils::TraceStream(Utils::LogLevel::Info, nullptr)
            << "Manifest:    " << Path << "\nId:          " << Parsed->Id
            << "\nTitle:       " << Parsed->IdentityString("title_id") << " " << Parsed->IdentityString("product_code")
            << " (" << Parsed->IdentityString("region") << ")\nApp version: " << Parsed->IdentityString("app_version")
            << "\nEntry point: " << Utils::FormatHex32(Parsed->IdentityU32("entry_point"))
            << "\nModules:     " << Parsed->Modules.size() << "\nImports:     " << Parsed->Imports.size()
            << "\nEntries:     " << Parsed->Entries.size() << " (" << Parsed->Entries.size() - Corroborating
            << " hints, " << Corroborating << " corroborating)\nHooks:       " << Parsed->Hooks.size()
            << "\nPatches:     " << Parsed->Patches.size() << "\nSections:    " << Parsed->HashedSectionCount()
            << " hashed";
        return EXIT_SUCCESS;
    }

    if (Action != "verify") {
        Utils::TraceLog(Utils::LogLevel::Error, "Manifest", "Unknown manifest action '%s'", Action.c_str());
        return EXIT_FAILURE;
    }

    const bool HashesOk = Manifest::VerifyHashes(*Parsed);
    for (const auto& E : Parsed->Errors) Utils::TraceLog(Utils::LogLevel::Error, "Manifest", "%s", E.c_str());
    for (const auto& W : Parsed->Warnings) Utils::TraceLog(Utils::LogLevel::Warning, "Manifest", "%s", W.c_str());

    bool PatchesOk = true;
    std::vector<std::string> PatchErrors;
    if (!Opts.RpxPath.empty()) {
        Core::Rpx::RpxLoader Loader;
        const auto Image = Loader.Load(Opts.RpxPath);
        if (!Image) {
            PatchErrors.push_back("cannot load image " + Opts.RpxPath.string());
            PatchesOk = false;
        } else {
            PatchesOk = Patches::Validate(*Parsed, *Image, PatchErrors);
        }
    } else {
        std::vector<Patches::EncodedPatch> Encoded;
        PatchesOk = Patches::Encode(*Parsed, Encoded, PatchErrors);
    }
    for (const auto& E : PatchErrors) Utils::TraceLog(Utils::LogLevel::Error, "Manifest", "%s", E.c_str());

    bool ImagesOk = true;
    if (!Opts.RpxPath.empty()) {
        std::vector<std::string> Problems;
        ImagesOk = Manifest::VerifyImage(*Parsed, Opts.RpxPath.string(), Problems);
        for (const auto& Problem : Problems) Utils::TraceLog(Utils::LogLevel::Error, "Manifest", "%s", Problem.c_str());
    }
    if (!HashesOk || !PatchesOk || !ImagesOk) return EXIT_FAILURE;

    Utils::TraceLog(Utils::LogLevel::Info, "Manifest",
                    "Manifest OK: %s (%zu hashed sections, %zu imports, %zu entries, %zu hooks, %zu patches)",
                    Parsed->Id.c_str(), Parsed->HashedSectionCount(), Parsed->Imports.size(), Parsed->Entries.size(),
                    Parsed->Hooks.size(), Parsed->Patches.size());
    return EXIT_SUCCESS;
}

} // namespace SplatPortEngine::Recompiler::Cli
