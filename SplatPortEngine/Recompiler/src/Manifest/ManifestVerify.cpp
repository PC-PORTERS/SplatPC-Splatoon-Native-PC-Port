#include "Manifest/ManifestParser.hpp"
#include "Utils.hpp"
#include "Utils/Binary.hpp"
#include <algorithm>
#include <filesystem>

namespace SplatPortEngine::Recompiler::Manifest::Detail {

std::string NormalizeAtom(std::string_view Raw) {
    const std::string Trimmed = Utils::Trim(Raw);
    if (Trimmed.size() > 2 && Trimmed[0] == '0' && (Trimmed[1] == 'x' || Trimmed[1] == 'X')) {
        std::string Tail = Trimmed.substr(2);
        while (!Tail.empty() && (Tail.back() == 'u' || Tail.back() == 'U')) Tail.pop_back();
        if (Utils::IsHex(Tail)) return "0x" + Utils::ToLower(Tail);
        return Trimmed;
    }
    if (Utils::IsHex(Trimmed)) return Utils::ToLower(Trimmed);
    return Trimmed;
}

} // namespace SplatPortEngine::Recompiler::Manifest::Detail

namespace SplatPortEngine::Recompiler::Manifest {

const std::string* ManifestDocument::IdentityValue(const std::string& Key) const {
    const auto It = Identity.find(Key);
    return It == Identity.end() ? nullptr : &It->second;
}

std::string ManifestDocument::IdentityString(const std::string& Key) const {
    const std::string* Value = IdentityValue(Key);
    return Value ? Utils::Trim(*Value) : std::string();
}

uint32_t ManifestDocument::IdentityU32(const std::string& Key, uint32_t Fallback) const {
    const std::string* Value = IdentityValue(Key);
    uint32_t Parsed = 0;
    return Value && Detail::ParseHexU32(*Value, Parsed) ? Parsed : Fallback;
}

bool VerifyImage(const ManifestDocument& Doc, const std::string& RpxPath, std::vector<std::string>& Problems) {
    std::error_code Ec;
    const auto Size = std::filesystem::file_size(RpxPath, Ec);
    if (Ec) {
        Problems.push_back("Cannot stat image " + RpxPath);
        return false;
    }
    const uint32_t ExpectedSize = Doc.IdentityU32("image_size");
    if (ExpectedSize && Size != ExpectedSize) {
        Problems.push_back("Image size mismatch: image " + std::to_string(Size) + " bytes, manifest " +
                           std::to_string(ExpectedSize));
    }
    const std::string ExpectedHash = Utils::ToLower(Doc.IdentityString("image_sha256"));
    if (!ExpectedHash.empty()) {
        std::string HashErr;
        const std::string Actual = Utils::FileSha256Hex(RpxPath, &HashErr);
        if (Actual.empty()) {
            Problems.push_back(HashErr.empty() ? "Cannot hash image" : HashErr);
        } else if (Actual != ExpectedHash) {
            Problems.push_back("Image sha256 mismatch: image " + Actual + ", manifest " + ExpectedHash);
        }
    }
    return Problems.empty();
}

std::vector<ImportEntry> ImportsByAddress(const ManifestDocument& Doc) {
    std::vector<ImportEntry> Sorted = Doc.Imports;
    std::sort(Sorted.begin(), Sorted.end(), [](const ImportEntry& A, const ImportEntry& B) {
        if (A.Address != B.Address) return A.Address < B.Address;
        if (A.Module != B.Module) return A.Module < B.Module;
        return A.Symbol < B.Symbol;
    });
    Sorted.erase(std::unique(Sorted.begin(), Sorted.end(),
                             [](const ImportEntry& A, const ImportEntry& B) { return A.Address == B.Address; }),
                 Sorted.end());
    return Sorted;
}

std::vector<std::string> HeaderPaths(const ManifestDocument& Doc) {
    std::vector<std::string> Paths;
    for (const auto& [Mod, Header] : Doc.Modules) {
        (void)Mod;
        const std::string Clean = Utils::Trim(Header);
        if (!Clean.empty() && std::find(Paths.begin(), Paths.end(), Clean) == Paths.end()) Paths.push_back(Clean);
    }
    std::sort(Paths.begin(), Paths.end());
    return Paths;
}

} // namespace SplatPortEngine::Recompiler::Manifest
