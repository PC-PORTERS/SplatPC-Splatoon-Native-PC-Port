#pragma once

#include "Manifest/ManifestTypes.hpp"
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace SplatPortEngine::Recompiler::Manifest {

struct ManifestDocument {
    std::string Path;
    std::string Id;
    std::map<std::string, std::string> Meta;
    std::map<std::string, std::string> Identity;
    std::map<std::string, std::string> Modules;
    std::vector<ImportEntry> Imports;
    std::vector<FunctionEntry> Entries;
    std::vector<uint32_t> Hooks;
    std::vector<PatchEntry> Patches;
    std::map<std::string, uint32_t> Globals;
    std::vector<BranchTableEntry> BranchTables;

    std::map<std::string, uint64_t> StoredHashes;
    std::map<std::string, uint64_t> ComputedHashes;
    std::set<std::string> IgnoredHashes;

    std::vector<std::string> Errors;
    std::vector<std::string> Warnings;

    const std::string* IdentityValue(const std::string& Key) const;
    std::string IdentityString(const std::string& Key) const;
    uint32_t IdentityU32(const std::string& Key, uint32_t Fallback = 0) const;
    size_t HashedSectionCount() const { return ComputedHashes.size(); }
};

struct ImageMatch {
    ManifestDocument Document;
    bool SizeKnown{false};
    bool SizeMatches{false};
    bool ShaKnown{false};
    bool ShaMatches{false};

    bool Exact() const { return ShaKnown && ShaMatches; }
    bool SizeOnly() const { return !ShaKnown && SizeKnown && SizeMatches; }
    bool Matches() const { return Exact() || SizeOnly(); }
};

} // namespace SplatPortEngine::Recompiler::Manifest
