#pragma once

#include "Manifest/ManifestDocument.hpp"
#include <optional>
#include <string>
#include <vector>

namespace SplatPortEngine::Recompiler::Manifest {

std::vector<std::string> DiscoverManifests(const std::vector<std::string>& Roots);
std::string IdentitySummary(const ManifestDocument& Doc);

std::vector<ImageMatch> MatchImage(const std::string& RpxPath, const std::vector<std::string>& ManifestPaths,
                                   std::vector<std::string>* Problems = nullptr);

std::optional<ManifestDocument> SelectForImage(const std::string& RpxPath, const std::vector<std::string>& Roots,
                                               std::string* OutError, std::vector<std::string>* Notes = nullptr);

std::optional<ManifestDocument> SelectForImageFrom(const std::string& RpxPath,
                                                   const std::vector<std::string>& ManifestPaths, std::string* OutError,
                                                   std::vector<std::string>* Notes = nullptr);

} // namespace SplatPortEngine::Recompiler::Manifest
