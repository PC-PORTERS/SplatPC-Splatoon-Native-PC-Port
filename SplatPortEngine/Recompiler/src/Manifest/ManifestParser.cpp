#include "Manifest/ManifestParser.hpp"
#include "Utils.hpp"
#include <algorithm>
#include <sstream>

namespace SplatPortEngine::Recompiler::Manifest::Detail {

using SectionMap = std::map<std::string, std::map<std::string, std::string>>;

void ParseImports(const SectionMap& Sections, ManifestDocument& Out) {
    const auto It = Sections.find("imports");
    if (It == Sections.end()) return;
    for (const auto& [Key, Value] : It->second) {
        if (Key == "hash") continue;
        const auto Bang = Key.find('!');
        if (Bang == std::string::npos || Bang == 0 || Bang + 1 >= Key.size()) {
            Out.Errors.push_back("[imports] key '" + Key + "' is not 'module!symbol'");
            continue;
        }
        ImportEntry Imp;
        Imp.Module = Utils::Trim(std::string_view(Key).substr(0, Bang));
        Imp.Symbol = Utils::Trim(std::string_view(Key).substr(Bang + 1));
        std::string AddrText = Value;
        if (const auto Space = Value.find_first_of(" \t"); Space != std::string::npos) {
            const std::string Mode = Utils::ToLower(Utils::Trim(Value.substr(Space)));
            AddrText = Value.substr(0, Space);
            if (Mode == "data") {
                Imp.IsData = true;
            } else {
                Out.Errors.push_back("[imports] " + Key + ": mode must be 'data'");
                continue;
            }
        }
        if (!ParseHexU32(AddrText, Imp.Address)) {
            Out.Errors.push_back("[imports] " + Key + ": bad address '" + AddrText + "'");
            continue;
        }
        Out.Imports.push_back(std::move(Imp));
    }
}

void ParseEntriesAndHooks(const SectionMap& Sections, ManifestDocument& Out) {
    if (const auto It = Sections.find("entries"); It != Sections.end()) {
        std::map<uint32_t, std::string> Seen;
        for (const auto& [Key, Value] : It->second) {
            if (Key == "hash") continue;
            FunctionEntry Entry;
            if (!ParseHexU32(Key, Entry.Address)) {
                Out.Errors.push_back("[entries] '" + Key + "' is not a 32-bit address");
                continue;
            }
            const std::string Mode = Utils::ToLower(Utils::Trim(Value));
            if (Mode == "force")
                Entry.Force = true;
            else if (Mode == "corroborate")
                Entry.Corroborate = true;
            else if (Mode != "normal")
                Out.Errors.push_back("[entries] " + Key + ": invalid mode");
            if (!Seen.emplace(Entry.Address, Key).second) {
                Out.Errors.push_back("[entries] duplicate address " + Key);
                continue;
            }
            Out.Entries.push_back(Entry);
        }
    }
    if (const auto It = Sections.find("hooks"); It != Sections.end()) {
        std::map<uint32_t, std::string> Seen;
        for (const auto& [Key, Value] : It->second) {
            if (Key == "hash") continue;
            uint32_t Addr = 0;
            if (!ParseHexU32(Key, Addr) || (Addr & 3u) != 0) {
                Out.Errors.push_back("[hooks] invalid aligned address '" + Key + "'");
                continue;
            }
            if (Utils::ToLower(Utils::Trim(Value)) != "hook") {
                Out.Errors.push_back("[hooks] " + Key + ": value must be 'hook'");
            }
            if (Seen.emplace(Addr, Key).second) Out.Hooks.push_back(Addr);
        }
    }
}

void ParsePatchesGlobalsAndTables(const SectionMap& Sections, ManifestDocument& Out) {
    if (const auto It = Sections.find("patches"); It != Sections.end()) {
        std::map<uint32_t, std::string> Seen;
        for (const auto& [Key, Value] : It->second) {
            if (Key == "hash") continue;
            PatchEntry Patch;
            if (!ParseHexU32(Key, Patch.Address) || (Patch.Address & 3u) != 0) {
                Out.Errors.push_back("[patches] invalid aligned address '" + Key + "'");
                continue;
            }
            Patch.Instruction = Utils::Trim(Value);
            if (Patch.Instruction.empty()) {
                Out.Errors.push_back("[patches] " + Key + ": missing instruction");
                continue;
            }
            if (Seen.emplace(Patch.Address, Key).second) Out.Patches.push_back(std::move(Patch));
        }
    }
    if (const auto It = Sections.find("globals"); It != Sections.end()) {
        for (const auto& [Key, Value] : It->second) {
            if (Key == "hash") continue;
            uint32_t Addr = 0;
            if (ParseHexU32(Value, Addr)) Out.Globals[Key] = Addr;
        }
    }
    if (const auto It = Sections.find("branch_tables"); It != Sections.end()) {
        for (const auto& [Key, Value] : It->second) {
            if (Key == "hash") continue;
            uint32_t Base = 0;
            if (!ParseHexU32(Key, Base)) continue;
            BranchTableEntry Table{Base, {}};
            for (const auto& Tok : Utils::SplitWhitespace(Value)) {
                uint32_t Tgt = 0;
                if (ParseHexU32(Tok, Tgt)) Table.Targets.push_back(Tgt);
            }
            Out.BranchTables.push_back(std::move(Table));
        }
    }
}

} // namespace SplatPortEngine::Recompiler::Manifest::Detail

namespace SplatPortEngine::Recompiler::Manifest {

std::optional<ManifestDocument> ParseFile(const std::string& Path, std::string* OutError) {
    const auto Text = Utils::ReadTextFile(Path, OutError);
    if (!Text) return std::nullopt;
    return ParseText(*Text, Path);
}

ManifestDocument ParseText(const std::string& Text, const std::string& Path) {
    ManifestDocument Out;
    Out.Path = Path;
    Detail::SectionMap Sections;
    std::string Current, Raw;
    std::istringstream Input(Text);
    unsigned LineNumber = 0;

    while (std::getline(Input, Raw)) {
        ++LineNumber;
        const std::string Line = Utils::Trim(Detail::StripComment(Raw));
        if (Line.empty()) continue;
        if (Line.front() == '[') {
            if (Line.back() != ']') {
                Out.Errors.push_back("line " + std::to_string(LineNumber) + ": unterminated section header");
                continue;
            }
            Current = Utils::ToLower(Utils::Trim(std::string_view(Line).substr(1, Line.size() - 2)));
            Sections[Current];
            continue;
        }
        const auto Eq = Line.find('=');
        if (Eq == std::string::npos || Current.empty()) {
            Out.Errors.push_back("line " + std::to_string(LineNumber) + ": invalid key/value entry");
            continue;
        }
        const std::string Key = Utils::Trim(std::string_view(Line).substr(0, Eq));
        const std::string Val = Utils::Trim(std::string_view(Line).substr(Eq + 1));
        if (Key.empty() || !Sections[Current].emplace(Key, Val).second) {
            Out.Errors.push_back("line " + std::to_string(LineNumber) + ": empty or duplicate key '" + Key + "'");
        }
    }

    Out.Meta = Sections["manifest"];
    Out.Identity = Sections["identity"];
    Out.Modules = Sections["modules"];
    Out.Identity.erase("hash");
    Out.Modules.erase("hash");
    if (const auto IdIt = Out.Meta.find("id"); IdIt != Out.Meta.end()) Out.Id = Utils::Trim(IdIt->second);
    if (const auto FmtIt = Out.Meta.find("format"); FmtIt == Out.Meta.end()) {
        Out.Warnings.push_back("missing [manifest] format");
    } else if (Utils::Trim(FmtIt->second) != FormatVersion) {
        Out.Warnings.push_back("format differs from " + std::string(FormatVersion));
    }

    Detail::ParseImports(Sections, Out);
    Detail::ParseEntriesAndHooks(Sections, Out);
    Detail::ParsePatchesGlobalsAndTables(Sections, Out);

    std::sort(Out.Imports.begin(), Out.Imports.end(), [](const ImportEntry& A, const ImportEntry& B) {
        return A.Module != B.Module ? A.Module < B.Module : A.Symbol < B.Symbol;
    });
    std::sort(Out.Entries.begin(), Out.Entries.end(),
              [](const FunctionEntry& A, const FunctionEntry& B) { return A.Address < B.Address; });
    std::sort(Out.Hooks.begin(), Out.Hooks.end());
    std::sort(Out.Patches.begin(), Out.Patches.end(),
              [](const PatchEntry& A, const PatchEntry& B) { return A.Address < B.Address; });
    std::sort(Out.BranchTables.begin(), Out.BranchTables.end(),
              [](const BranchTableEntry& A, const BranchTableEntry& B) { return A.Base < B.Base; });

    for (const auto& [Name, Pairs] : Sections) {
        if (!IsHashedSection(Name)) continue;
        const auto Stored = Pairs.find("hash");
        if (Stored != Pairs.end() && Utils::ToLower(Utils::Trim(Stored->second)) == "undefined") {
            Out.IgnoredHashes.insert(Name);
            continue;
        }
        Out.ComputedHashes[Name] = ComputeSectionHash(Pairs);
        if (Stored == Pairs.end()) {
            Out.Warnings.push_back("section [" + Name + "] has no hash line");
            continue;
        }
        const auto ParsedHash = Utils::ParseHexU64(Stored->second);
        if (!ParsedHash) {
            Out.Errors.push_back("[" + Name + "] hash is not a 64-bit value");
            continue;
        }
        Out.StoredHashes[Name] = *ParsedHash;
    }
    return Out;
}

} // namespace SplatPortEngine::Recompiler::Manifest
