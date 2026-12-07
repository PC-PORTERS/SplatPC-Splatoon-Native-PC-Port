#pragma once

#include "Manifest/ManifestDocument.hpp"
#include <string>
#include <vector>

namespace SplatPortEngine::Recompiler::Manifest {

// Emits address headers, PltAutoRegister.cpp, PltStubs.cpp, GameRevision.hpp,
// and GameBranchTables.hpp into OutDir (typically ${CMAKE_BINARY_DIR}/generated/Manifest).
bool EmitArtifacts(const ManifestDocument& Doc, const std::string& OutDir, std::vector<std::string>& Written,
                   std::string* OutError = nullptr, const ManifestDocument* BaseDoc = nullptr);

} // namespace SplatPortEngine::Recompiler::Manifest
