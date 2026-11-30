#include "Manifest/ManifestParser.hpp"
#include "Utils.hpp"
#include "Utils/Binary.hpp"
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <sstream>

namespace SplatPortEngine::Recompiler::Manifest::Detail {

bool AllHex(std::string_view Text) {
    if (Text.empty()) return false;
    for (unsigned char Ch : Text) {
        if (!std::isxdigit(Ch)) return false;
    }
    return true;
}

std::string StripComment(std::string_view Line) {
    for (size_t Index = 0; Index < Line.size(); ++Index) {
        if (Line[Index] == '#') return std::string(Line.substr(0, Index));
        if (Line[Index] == '/' && Index + 1 < Line.size() && Line[Index + 1] == '/') {
            return std::string(Line.substr(0, Index));
        }
    }
    return std::string(Line);
}

bool ParseHexU32(std::string_view Raw, uint32_t& Out) {
    std::string Clean = Utils::Trim(Raw);
    if (Clean.size() > 2 && Clean[0] == '0' && (Clean[1] == 'x' || Clean[1] == 'X')) Clean = Clean.substr(2);
    while (!Clean.empty() && (Clean.back() == 'u' || Clean.back() == 'U')) Clean.pop_back();
    if (Clean.empty() || Clean.size() > 8 || !AllHex(Clean)) return false;
    const auto Parsed = Utils::ParseHexU64(Clean);
    if (!Parsed || *Parsed > UINT32_MAX) return false;
    Out = static_cast<uint32_t>(*Parsed);
    return true;
}

std::string NormalizeAtom(std::string_view Raw) {
    const std::string Trimmed = Utils::Trim(Raw);
    if (Trimmed.size() > 2 && Trimmed[0] == '0' && (Trimmed[1] == 'x' || Trimmed[1] == 'X')) {
        std::string Tail = Trimmed.substr(2);
        while (!Tail.empty() && (Tail.back() == 'u' || Tail.back() == 'U')) Tail.pop_back();
        if (AllHex(Tail)) return "0x" + Utils::ToLower(Tail);
        return Trimmed;
    }
    if (AllHex(Trimmed)) return Utils::ToLower(Trimmed);
    return Trimmed;
}

std::string NormalizeValue(const std::string& Raw) {
    const std::string Trimmed = Utils::Trim(Raw);
    const auto Space = Trimmed.find_first_of(" \t");
    if (Space != std::string::npos) {
        const std::string Head = Trimmed.substr(0, Space);
        const std::string Tail = Utils::Trim(Trimmed.substr(Space));
        uint32_t Ignored = 0;
        if (ParseHexU32(Head, Ignored) && !Tail.empty() && Tail.find_first_of(" \t") == std::string::npos) {
            return NormalizeAtom(Head) + " " + Utils::ToLower(Tail);
        }
    }
    return NormalizeAtom(Trimmed);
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

bool IsHashedSection(const std::string& Name) {
    return Name == "identity" || Name == "modules" || Name == "imports" || Name == "entries" || Name == "hooks" ||
           Name == "patches";
}

uint64_t ComputeSectionHash(const std::map<std::string, std::string>& Pairs) {
    std::vector<std::pair<std::string, std::string>> Ordered;
    Ordered.reserve(Pairs.size());
    for (const auto& [Key, Value] : Pairs) {
        if (Key != "hash") Ordered.emplace_back(Key, Detail::NormalizeValue(Value));
    }
    std::sort(Ordered.begin(), Ordered.end());
    uint64_t Hash = Utils::Fnv1a64Basis;
    auto Mix = [&Hash](unsigned char Byte) {
        Hash ^= Byte;
        Hash *= Utils::Fnv1a64Prime;
    };
    for (const auto& [Key, Value] : Ordered) {
        for (char Ch : Key) Mix(static_cast<unsigned char>(Ch));
        Mix(0x1Fu);
        for (char Ch : Value) Mix(static_cast<unsigned char>(Ch));
        Mix('\n');
    }
    return Hash;
}

bool VerifyHashes(ManifestDocument& Doc) {
    bool Ok = Doc.Errors.empty();
    for (const auto& [Name, Computed] : Doc.ComputedHashes) {
        if (Doc.IgnoredHashes.contains(Name)) continue;
        const auto Stored = Doc.StoredHashes.find(Name);
        if (Stored == Doc.StoredHashes.end()) {
            Doc.Errors.push_back("[" + Name + "] has no hash line (run 'manifest seal')");
            Ok = false;
            continue;
        }
        if (Stored->second != Computed) {
            Doc.Errors.push_back("[" + Name + "] hash mismatch: file " + Utils::FormatHex64(Stored->second) +
                                 ", content " + Utils::FormatHex64(Computed));
            Ok = false;
        }
    }
    return Ok;
}

bool SealFile(const std::string& Path, std::string* OutError) {
    const auto Text = Utils::ReadTextFile(Path, OutError);
    if (!Text) return false;
    const ManifestDocument Parsed = ParseText(*Text, Path);
    if (!Parsed.Errors.empty()) {
        if (OutError) *OutError = Parsed.Errors.front();
        return false;
    }

    std::vector<std::string> Output;
    std::istringstream Stream(*Text);
    std::string Line, Current;
    bool PendingHash = false;
    auto FlushPending = [&]() {
        if (!PendingHash) return;
        if (const auto It = Parsed.ComputedHashes.find(Current); It != Parsed.ComputedHashes.end()) {
            Output.push_back("hash = " + Utils::FormatHex64(It->second));
        }
        PendingHash = false;
    };

    while (std::getline(Stream, Line)) {
        const std::string Bare = Utils::Trim(Detail::StripComment(Line));
        if (!Bare.empty() && Bare.front() == '[' && Bare.back() == ']') {
            FlushPending();
            Output.push_back(Line);
            Current = Utils::ToLower(Utils::Trim(std::string_view(Bare).substr(1, Bare.size() - 2)));
            PendingHash = IsHashedSection(Current) && !Parsed.StoredHashes.contains(Current) &&
                          !Parsed.IgnoredHashes.contains(Current);
            continue;
        }
        const auto Eq = Bare.find('=');
        if (Eq != std::string::npos && Utils::ToLower(Utils::Trim(std::string_view(Bare).substr(0, Eq))) == "hash") {
            if (const auto It = Parsed.ComputedHashes.find(Current); It != Parsed.ComputedHashes.end()) {
                Output.push_back("hash = " + Utils::FormatHex64(It->second));
                continue;
            }
        }
        Output.push_back(Line);
    }
    FlushPending();

    std::string Rebuilt;
    for (size_t Index = 0; Index < Output.size(); ++Index) {
        Rebuilt += Output[Index];
        Rebuilt += '\n';
    }
    return Utils::WriteTextFile(Path, Rebuilt, OutError);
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
