#pragma once

#include "Cli/CliOptions.hpp"
#include "Manifest/ManifestDocument.hpp"
#include <optional>
#include <string>
#include <vector>

#include <set>

namespace SplatPortEngine::Recompiler::Cli {

std::vector<std::string> ManifestRoots(const CliOptions& Opts, const char* Argv0);
std::optional<Manifest::ManifestDocument> LoadManifestForCli(const CliOptions& Opts, const char* Argv0,
                                                             std::string* OutPathUsed);
int RunManifestCommand(const CliOptions& Opts, const char* Argv0);
bool LoadAnalyzerEntries(const std::string& Path, std::set<uint32_t>& OutEntries, bool Verbose);
bool LoadExtraHooks(const std::string& Path, std::set<uint32_t>& OutHooked);

} // namespace SplatPortEngine::Recompiler::Cli
