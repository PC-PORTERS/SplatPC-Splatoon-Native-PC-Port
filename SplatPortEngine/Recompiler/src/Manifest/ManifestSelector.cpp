#include "Manifest/ManifestSelector.hpp"
#include "Manifest/ManifestParser.hpp"
#include "Utils.hpp"
#include <algorithm>
#include <cctype>
#include <filesystem>

namespace SplatPortEngine::Recompiler::Manifest::Detail {

std::optional<std::string> ReadXmlField(const std::filesystem::path& Path, std::string_view Tag) {
    const auto Text = Utils::ReadTextFile(Path.string(), nullptr);
    if (!Text) return std::nullopt;
    const std::string OpenPrefix = "<" + std::string(Tag);
    const std::string CloseTag = "</" + std::string(Tag) + ">";
    size_t Pos = 0;
    while ((Pos = Text->find(OpenPrefix, Pos)) != std::string::npos) {
        const size_t After = Pos + OpenPrefix.size();
        if (After < Text->size() &&
            ((*Text)[After] == '>' || std::isspace(static_cast<unsigned char>((*Text)[After])))) {
            const size_t Body = Text->find('>', After);
            const size_t End = Body == std::string::npos ? std::string::npos : Text->find(CloseTag, Body + 1);
            if (Body != std::string::npos && End != std::string::npos) {
                return Utils::Trim(std::string_view(*Text).substr(Body + 1, End - Body - 1));
            }
            return std::nullopt;
        }
        Pos = After;
    }
    return std::nullopt;
}

std::string RegionFromProductCode(std::string_view Product) {
    const auto Dash = Product.rfind('-');
    const std::string_view Suffix = Dash == std::string_view::npos ? Product : Product.substr(Dash + 1);
    if (Suffix.empty()) return {};
    switch (static_cast<char>(std::toupper(static_cast<unsigned char>(Suffix.back())))) {
    case 'J': return "JPN";
    case 'E': return "USA";
    case 'P': return "EUR";
    default: return {};
    }
}

std::map<std::string, std::string> SiblingDumpIdentity(const std::string& RpxPath) {
    std::map<std::string, std::string> Info;
    const std::filesystem::path CodeDir = std::filesystem::path(RpxPath).parent_path();
    const std::filesystem::path AppXml = CodeDir / "app.xml";
    const std::filesystem::path MetaXml = CodeDir.parent_path() / "meta" / "meta.xml";

    if (const auto TitleId = ReadXmlField(AppXml, "title_id"); TitleId && !TitleId->empty()) {
        Info["title_id"] = "0x" + *TitleId;
    }
    if (const auto TitleVer = ReadXmlField(AppXml, "title_version")) {
        uint32_t Parsed = 0;
        if (ParseHexU32(*TitleVer, Parsed)) {
            char Buf[16];
            std::snprintf(Buf, sizeof(Buf), "0x%04X", Parsed);
            Info["title_version"] = Buf;
            Info["app_version"] = std::to_string(Parsed);
        }
    }
    if (const auto Product = ReadXmlField(MetaXml, "product_code"); Product && !Product->empty()) {
        Info["product_code"] = *Product;
        if (const std::string Region = RegionFromProductCode(*Product); !Region.empty()) Info["region"] = Region;
    }
    if (!Info.contains("region")) {
        if (const auto MaskStr = ReadXmlField(MetaXml, "region")) {
            uint32_t Mask = 0;
            if (ParseHexU32(*MaskStr, Mask)) {
                if (Mask == 1)
                    Info["region"] = "JPN";
                else if (Mask == 2)
                    Info["region"] = "USA";
                else if (Mask == 4)
                    Info["region"] = "EUR";
            }
        }
    }
    return Info;
}

std::vector<ImageMatch*> DisambiguateWinners(const std::string& RpxPath, std::vector<ImageMatch*>& Winners) {
    const auto Derived = SiblingDumpIdentity(RpxPath);
    if (Derived.empty()) return Winners;
    static constexpr const char* Keys[] = {"title_id", "product_code", "region", "title_version", "app_version"};
    int BestMatches = 0;
    std::vector<std::pair<int, ImageMatch*>> Clean;
    for (ImageMatch* Candidate : Winners) {
        int Matches = 0, Conflicts = 0;
        for (const char* Key : Keys) {
            const auto It = Derived.find(Key);
            const std::string Actual = Candidate->Document.IdentityString(Key);
            if (It == Derived.end() || It->second.empty() || Actual.empty()) continue;
            const bool IsHexKey = std::string_view(Key) == "title_id" || std::string_view(Key) == "title_version";
            const bool Same = IsHexKey ? (NormalizeAtom(It->second) == NormalizeAtom(Actual))
                                       : (Utils::ToLower(It->second) == Utils::ToLower(Actual));
            if (Same)
                ++Matches;
            else
                ++Conflicts;
        }
        if (Conflicts == 0 && Matches > 0) {
            BestMatches = std::max(BestMatches, Matches);
            Clean.emplace_back(Matches, Candidate);
        }
    }
    std::vector<ImageMatch*> Narrowed;
    for (const auto& [Matches, Candidate] : Clean) {
        if (Matches == BestMatches) Narrowed.push_back(Candidate);
    }
    return Narrowed.size() == 1 ? Narrowed : Winners;
}

} // namespace SplatPortEngine::Recompiler::Manifest::Detail

namespace SplatPortEngine::Recompiler::Manifest {

std::vector<std::string> DiscoverManifests(const std::vector<std::string>& Roots) {
    std::vector<std::string> Found;
    for (const std::string& RootText : Roots) {
        if (RootText.empty()) continue;
        std::error_code Ec;
        const std::filesystem::path Root(RootText);
        if (!std::filesystem::is_directory(Root, Ec)) continue;
        std::vector<std::filesystem::path> Dirs{Root / "Manifest"};
        if (Utils::ToLower(Root.filename().string()) == "manifest") Dirs.push_back(Root);
        for (const auto& Dir : Dirs) {
            Ec.clear();
            if (!std::filesystem::is_directory(Dir, Ec)) continue;
            for (std::filesystem::directory_iterator It(Dir, Ec), End; !Ec && It != End; It.increment(Ec)) {
                std::error_code FileEc;
                if (!It->is_regular_file(FileEc)) continue;
                if (Utils::ToLower(It->path().extension().string()) != ".manifest") continue;
                std::error_code CanonEc;
                const auto Canon = std::filesystem::weakly_canonical(It->path(), CanonEc);
                Found.push_back((CanonEc ? It->path() : Canon).string());
            }
        }
    }
    std::sort(Found.begin(), Found.end());
    Found.erase(std::unique(Found.begin(), Found.end()), Found.end());
    return Found;
}

std::string IdentitySummary(const ManifestDocument& Doc) {
    std::string Text = Doc.Id.empty() ? "(no id)" : Doc.Id;
    std::vector<std::string> Tags;
    for (const char* Key : {"title_id", "product_code", "region"}) {
        if (const std::string Val = Doc.IdentityString(Key); !Val.empty()) Tags.push_back(Val);
    }
    if (!Tags.empty()) {
        Text += " [";
        for (size_t Index = 0; Index < Tags.size(); ++Index) Text += (Index ? " " : "") + Tags[Index];
        Text += "]";
    }
    if (const std::string Size = Doc.IdentityString("image_size"); !Size.empty()) Text += " size=" + Size;
    if (const std::string Sha = Utils::ToLower(Doc.IdentityString("image_sha256")); !Sha.empty())
        Text += " sha256=" + Sha;
    return Text;
}

std::vector<ImageMatch> MatchImage(const std::string& RpxPath, const std::vector<std::string>& ManifestPaths,
                                   std::vector<std::string>* Problems) {
    std::vector<ImageMatch> Matches;
    std::error_code Ec;
    const auto ImageSize = std::filesystem::file_size(RpxPath, Ec);
    if (Ec) {
        if (Problems) Problems->push_back("Cannot stat image " + RpxPath);
        return Matches;
    }
    std::string HashErr;
    const std::string ImageSha = Utils::ToLower(Utils::FileSha256Hex(RpxPath, &HashErr));
    if (ImageSha.empty()) {
        if (Problems) Problems->push_back(HashErr);
        return Matches;
    }
    for (const std::string& Path : ManifestPaths) {
        std::string ParseErr;
        auto Parsed = ParseFile(Path, &ParseErr);
        if (!Parsed) {
            if (Problems) Problems->push_back(ParseErr);
            continue;
        }
        ImageMatch Match;
        Match.SizeKnown = Parsed->IdentityValue("image_size") != nullptr;
        Match.SizeMatches = Match.SizeKnown && ImageSize == Parsed->IdentityU32("image_size");
        const std::string Expected = Utils::ToLower(Parsed->IdentityString("image_sha256"));
        Match.ShaKnown = !Expected.empty();
        Match.ShaMatches = Match.ShaKnown && Expected == ImageSha;
        Match.Document = std::move(*Parsed);
        Matches.push_back(std::move(Match));
    }
    return Matches;
}

std::optional<ManifestDocument> SelectForImageFrom(const std::string& RpxPath,
                                                   const std::vector<std::string>& ManifestPaths, std::string* OutError,
                                                   std::vector<std::string>* Notes) {
    std::vector<std::string> Problems;
    std::vector<ImageMatch> Matches = MatchImage(RpxPath, ManifestPaths, &Problems);
    int Best = 0;
    for (const auto& Match : Matches) Best = std::max(Best, Match.Exact() ? 2 : Match.SizeOnly() ? 1 : 0);
    std::vector<ImageMatch*> Winners;
    for (auto& Match : Matches) {
        if ((Best == 2 && Match.Exact()) || (Best == 1 && Match.SizeOnly())) Winners.push_back(&Match);
    }
    if (Winners.size() > 1) Winners = Detail::DisambiguateWinners(RpxPath, Winners);
    if (Notes) {
        for (const auto& Match : Matches) {
            Notes->push_back(Match.Document.Path + ": " + IdentitySummary(Match.Document) +
                             (Match.Exact()      ? " [matches]"
                              : Match.SizeOnly() ? " [size-only]"
                                                 : " [no]"));
        }
        for (const auto& Problem : Problems) Notes->push_back(Problem);
    }
    if (Best > 0 && Winners.size() == 1) return std::move(Winners.front()->Document);
    if (OutError) {
        *OutError = (Best == 0 ? "No manifest describes " : "Multiple manifests describe ") + RpxPath;
        for (const auto& Match : Matches)
            *OutError += "\n  " + Match.Document.Path + ": " + IdentitySummary(Match.Document);
        for (const auto& Problem : Problems) *OutError += "\n  " + Problem;
    }
    return std::nullopt;
}

std::optional<ManifestDocument> SelectForImage(const std::string& RpxPath, const std::vector<std::string>& Roots,
                                               std::string* OutError, std::vector<std::string>* Notes) {
    const std::vector<std::string> Paths = DiscoverManifests(Roots);
    if (Paths.empty()) {
        if (OutError) *OutError = "No *.manifest files found";
        return std::nullopt;
    }
    return SelectForImageFrom(RpxPath, Paths, OutError, Notes);
}

} // namespace SplatPortEngine::Recompiler::Manifest
