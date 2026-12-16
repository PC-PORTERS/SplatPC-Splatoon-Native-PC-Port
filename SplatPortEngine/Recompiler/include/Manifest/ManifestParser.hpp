#pragma once

#include "Manifest/ManifestDocument.hpp"
#include "Utils.hpp"
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace SplatPortEngine::Recompiler::Manifest {

std::optional<ManifestDocument> ParseFile(const std::string& Path, std::string* OutError = nullptr);
ManifestDocument ParseText(const std::string& Text, const std::string& Path);

bool VerifyImage(const ManifestDocument& Doc, const std::string& RpxPath, std::vector<std::string>& Problems);

std::vector<ImportEntry> ImportsByAddress(const ManifestDocument& Doc);
std::vector<std::string> HeaderPaths(const ManifestDocument& Doc);

// Internal parsing helpers exposed for split translation units.
namespace Detail {
using Utils::StripComment;
inline bool ParseHexU32(std::string_view Raw, uint32_t& Out) {
    return Utils::ParseHex(Raw, Out);
}
std::string NormalizeAtom(std::string_view Raw);
} // namespace Detail

} // namespace SplatPortEngine::Recompiler::Manifest
