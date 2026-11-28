#include "Online/IntegrityProof.hpp"
#include "Utils/CryptoHash.hpp"

#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <optional>
#include <utility>
#include <vector>

namespace SplatPortEngine::Runtime::Online {
namespace ProofDetail {

static std::filesystem::path Utf8Path(const std::string& Text) {
    return std::filesystem::path(std::u8string(Text.begin(), Text.end()));
}

static std::optional<std::string> HashFile(const std::filesystem::path& Path) {
    std::ifstream In(Path, std::ios::binary);
    if (!In) return std::nullopt;
    Utils::Sha256Hasher Hash;
    std::vector<char> Block(1u << 20);
    std::string Kept;
    while (In) {
        In.read(Block.data(), std::streamsize(Block.size()));
        const auto Got = static_cast<size_t>(In.gcount());
        Kept.clear();
        for (size_t I = 0; I < Got; ++I) {
            if (Block[I] != '\r') Kept += Block[I];
        }
        Hash.Update(Kept.data(), Kept.size());
    }
    if (In.bad()) return std::nullopt;
    return Hash.HexDigest();
}

static std::optional<std::vector<std::pair<std::string, std::string>>> ReadManifest(const std::filesystem::path& Path) {
    std::ifstream In(Path, std::ios::binary);
    if (!In) return std::nullopt;
    const std::string Text((std::istreambuf_iterator<char>(In)), std::istreambuf_iterator<char>());
    std::vector<std::pair<std::string, std::string>> Entries;
    size_t Start = 0;
    while (Start <= Text.size()) {
        size_t End = Text.find('\n', Start);
        if (End == std::string::npos) End = Text.size();
        std::string Line;
        for (size_t I = Start; I < End; ++I) {
            if (Text[I] != '\r') Line += Text[I];
        }
        const size_t Space = Line.find(' ');
        const std::string Digest = Line.substr(0, Space);
        const std::string Name = Space == std::string::npos ? std::string() : Line.substr(Space + 1);
        if (Digest.size() == 64 && !Name.empty()) Entries.emplace_back(Digest, Name);
        Start = End + 1;
    }
    return Entries;
}

} // namespace ProofDetail

std::filesystem::path ResolveIntegrityRoot(const std::filesystem::path& GameDir,
                                           const std::filesystem::path& DefaultRoot) {
    if (const char* Env = std::getenv("RBREW_INTEGRITY_ROOT"); Env && *Env) {
        return std::filesystem::path(std::u8string(Env, Env + std::strlen(Env)));
    }
    const std::filesystem::path Parent = GameDir.parent_path();
    for (const auto& Dir : {Parent, GameDir, DefaultRoot}) {
        std::error_code Ec;
        if (!Dir.empty() && std::filesystem::exists(Dir / "scripts" / "integrity-manifest.txt", Ec)) return Dir;
    }
    return Parent;
}

Attestation AttestInstall(const std::filesystem::path& Root, std::string Version) {
    Attestation Result{std::move(Version), {}};
    const auto Entries = ProofDetail::ReadManifest(Root / "scripts" / "integrity-manifest.txt");
    if (!Entries || Entries->empty()) return Result;
    std::string Text;
    for (const auto& [Digest, Name] : *Entries) {
        const auto Mine = ProofDetail::HashFile(Root / ProofDetail::Utf8Path(Name));
        Text += Mine ? *Mine : std::string(64, '0');
        Text += ' ';
        Text += Name;
        Text += '\n';
    }
    Result.Code = Utils::Sha256Hex(Text);
    return Result;
}

} // namespace SplatPortEngine::Runtime::Online
