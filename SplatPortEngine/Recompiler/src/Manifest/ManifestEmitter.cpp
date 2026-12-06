#include "Manifest/ManifestEmitter.hpp"
#include "Manifest/ManifestParser.hpp"
#include "Utils.hpp"
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <sstream>

namespace SplatPortEngine::Recompiler::Manifest::Detail {

std::string MapHeaderPath(const std::string& RawPath) {
    if (RawPath == "os/coreinit/coreinit_addrs.h") return "Addresses/CoreInitAddrs.hpp";
    if (RawPath == "os/gx2/gx2_addrs.h") return "Addresses/Gx2Addrs.hpp";
    if (RawPath == "os/padscore/padscore_addrs.h") return "Addresses/PadScoreAddrs.hpp";
    if (RawPath == "os/snd_core/snd_core_addrs.h") return "Addresses/SndCoreAddrs.hpp";
    if (RawPath == "os/vpad/vpad_addrs.h") return "Addresses/VpadAddrs.hpp";
    if (RawPath == "os/stubs/stubs_addrs.h") return "Addresses/StubsAddrs.hpp";
    return RawPath;
}

std::string ToUpperIdent(std::string_view Key) {
    std::string Out;
    Out.reserve(Key.size());
    for (unsigned char Ch : Key) Out.push_back(static_cast<char>(std::toupper(Ch)));
    return Out;
}

std::string ToPascalIdent(std::string_view Snake) {
    std::string Out;
    bool UpperNext = true;
    for (unsigned char Ch : Snake) {
        if (Ch == '_' || Ch == '-') {
            UpperNext = true;
            continue;
        }
        Out.push_back(static_cast<char>(UpperNext ? std::toupper(Ch) : std::tolower(Ch)));
        UpperNext = false;
    }
    return Out;
}

bool EmitAddressHeaders(const ManifestDocument& Doc, const std::filesystem::path& Root, const std::string& Banner,
                        std::vector<std::string>& Written, std::string* OutError) {
    std::vector<std::string> UniqueTargets;
    for (const auto& Raw : HeaderPaths(Doc)) {
        const std::string Mapped = MapHeaderPath(Raw);
        if (std::find(UniqueTargets.begin(), UniqueTargets.end(), Mapped) == UniqueTargets.end()) {
            UniqueTargets.push_back(Mapped);
        }
    }
    for (const std::string& Target : UniqueTargets) {
        std::vector<std::string> Modules;
        for (const auto& [Mod, RawHeader] : Doc.Modules) {
            if (MapHeaderPath(Utils::Trim(RawHeader)) == Target) Modules.push_back(Mod);
        }
        std::sort(Modules.begin(), Modules.end());

        std::ostringstream Out;
        Out << Banner << "#pragma once\n";
        for (const std::string& Mod : Modules) {
            std::vector<const ImportEntry*> Symbols;
            for (const auto& Imp : Doc.Imports) {
                if (Imp.Module == Mod) Symbols.push_back(&Imp);
            }
            if (Symbols.empty()) continue;
            std::sort(Symbols.begin(), Symbols.end(), [](const ImportEntry* A, const ImportEntry* B) {
                return A->Address != B->Address ? A->Address < B->Address : A->Symbol < B->Symbol;
            });
            Out << "\n// --- " << Mod << " ---\n";
            for (const ImportEntry* Sym : Symbols) {
                Out << "#define ADDR_" << Sym->Symbol << " " << Utils::FormatHex32(Sym->Address) << "u\n";
            }
        }
        if (!Utils::WriteFileIfChanged((Root / Target).string(), Out.str(), OutError)) return false;
        Written.push_back(Target);
    }
    return true;
}

bool EmitRevisionAndTables(const ManifestDocument& Doc, const ManifestDocument* BaseDoc,
                           const std::filesystem::path& Root, const std::string& Banner,
                           std::vector<std::string>& Written, std::string* OutError) {
    const std::string AppVerStr = Doc.IdentityString("app_version");
    const uint32_t Revision = AppVerStr.empty() ? 16u : static_cast<uint32_t>(std::stoul(AppVerStr));

    std::ostringstream RevOut;
    RevOut << Banner << "#pragma once\n#include <cstdint>\n\n"
           << "#ifndef SPLATPORT_GAME_REVISION\n#define SPLATPORT_GAME_REVISION " << Revision << "\n#endif\n\n"
           << "namespace SplatPortEngine::Manifest {\n\nnamespace Identity {\n"
           << "inline constexpr uint32_t EntryPoint = " << Utils::FormatHex32(Doc.IdentityU32("entry_point")) << "u;\n"
           << "inline constexpr uint32_t SdaBase = " << Utils::FormatHex32(Doc.IdentityU32("sda_base")) << "u;\n"
           << "inline constexpr uint32_t Sda2Base = " << Utils::FormatHex32(Doc.IdentityU32("sda2_base")) << "u;\n"
           << "} // namespace Identity\n\nnamespace Globals {\n";
    for (const auto& [Key, Val] : Doc.Globals) {
        RevOut << "inline constexpr uint32_t " << ToPascalIdent(Key) << " = " << Utils::FormatHex32(Val) << "u;\n";
        RevOut << "#define SPLATPORT_HAS_GLOBAL_" << ToUpperIdent(Key) << " 1\n";
    }
    RevOut << "} // namespace Globals\n\nconstexpr uint32_t RelocateBaseAddress(uint32_t Address) {\n";

    std::map<uint32_t, uint32_t> Pairs;
    if (BaseDoc) {
        std::map<std::string, uint32_t> BaseImports, CurImports;
        for (const auto& Imp : BaseDoc->Imports) BaseImports[Imp.Module + "!" + Imp.Symbol] = Imp.Address;
        for (const auto& Imp : Doc.Imports) CurImports[Imp.Module + "!" + Imp.Symbol] = Imp.Address;
        for (const auto& [Sym, Addr] : BaseImports) {
            if (const auto It = CurImports.find(Sym); It != CurImports.end() && It->second != Addr) {
                Pairs[Addr] = It->second;
            }
        }
        for (const char* GlobalKey : {"heap_alloc_slot", "heap_alloc_ex_slot", "heap_free_slot", "fopen_max_slot"}) {
            const auto BIt = BaseDoc->Globals.find(GlobalKey);
            const auto CIt = Doc.Globals.find(GlobalKey);
            if (BIt != BaseDoc->Globals.end() && CIt != Doc.Globals.end() && BIt->second != CIt->second) {
                Pairs[BIt->second] = CIt->second;
            }
        }
    }
    if (!Pairs.empty()) {
        RevOut << "    switch (Address) {\n";
        for (const auto& [From, To] : Pairs) {
            RevOut << "    case " << Utils::FormatHex32(From) << "u: return " << Utils::FormatHex32(To) << "u;\n";
        }
        RevOut << "    default: return Address;\n    }\n";
    } else {
        RevOut << "    return Address;\n";
    }
    RevOut << "}\n\n} // namespace SplatPortEngine::Manifest\n";
    if (!Utils::WriteFileIfChanged((Root / "GameRevision.hpp").string(), RevOut.str(), OutError)) return false;
    Written.push_back("GameRevision.hpp");

    std::ostringstream TblOut;
    TblOut << Banner << "#pragma once\n#include <cstdint>\n\nnamespace SplatPortEngine::Manifest {\n\n"
           << "struct BranchTable {\n    uint32_t Base;\n    unsigned Count;\n    const uint32_t* Targets;\n};\n\n";
    for (size_t Index = 0; Index < Doc.BranchTables.size(); ++Index) {
        TblOut << "inline constexpr uint32_t BranchTableTargets" << Index << "[] = {";
        for (size_t J = 0; J < Doc.BranchTables[Index].Targets.size(); ++J) {
            if (J) TblOut << ", ";
            TblOut << Utils::FormatHex32(Doc.BranchTables[Index].Targets[J]) << "u";
        }
        TblOut << "};\n";
    }
    TblOut << "inline constexpr BranchTable BranchTables[] = {\n";
    for (size_t Index = 0; Index < Doc.BranchTables.size(); ++Index) {
        TblOut << "    {" << Utils::FormatHex32(Doc.BranchTables[Index].Base) << "u, "
               << Doc.BranchTables[Index].Targets.size() << "u, BranchTableTargets" << Index << "},\n";
    }
    TblOut << "    {0u, 0u, nullptr},\n};\n"
           << "inline constexpr unsigned BranchTableCount = " << Doc.BranchTables.size() << "u;\n\n"
           << "} // namespace SplatPortEngine::Manifest\n";
    if (!Utils::WriteFileIfChanged((Root / "GameBranchTables.hpp").string(), TblOut.str(), OutError)) return false;
    Written.push_back("GameBranchTables.hpp");
    return true;
}

} // namespace SplatPortEngine::Recompiler::Manifest::Detail

namespace SplatPortEngine::Recompiler::Manifest {

bool EmitArtifacts(const ManifestDocument& Doc, const std::string& OutDir, std::vector<std::string>& Written,
                   std::string* OutError, const ManifestDocument* BaseDoc) {
    const std::filesystem::path Root(OutDir);
    const std::string Banner = "// AUTO-GENERATED from manifest '" + Doc.Id + "' (" +
                               std::filesystem::path(Doc.Path).filename().string() + ") -- DO NOT EDIT\n";

    if (!Detail::EmitAddressHeaders(Doc, Root, Banner, Written, OutError)) return false;
    if (!Detail::EmitRevisionAndTables(Doc, BaseDoc, Root, Banner, Written, OutError)) return false;

    const auto SortedImports = ImportsByAddress(Doc);
    {
        std::ostringstream Out;
        Out << Banner << "#include \"Core/RuntimeApi.hpp\"\n\n"
            << "namespace SplatPortEngine::Runtime {\n"
            << "void Stub(CPUState* Cpu);\n"
            << "void PltAutoRegister(CPUState* Cpu) {\n";
        for (const auto& Imp : SortedImports) {
            if (Imp.IsData) continue;
            Out << "    RegisterFunc(Cpu, " << Utils::FormatHex32(Imp.Address) << "u, Stub); // " << Imp.Module
                << "::" << Imp.Symbol << "\n";
        }
        Out << "}\n} // namespace SplatPortEngine::Runtime\n";
        if (!Utils::WriteFileIfChanged((Root / "PltAutoRegister.cpp").string(), Out.str(), OutError)) return false;
        Written.push_back("PltAutoRegister.cpp");
    }

    {
        const std::string ModName =
            Doc.IdentityString("module_name").empty() ? "Gambit" : Doc.IdentityString("module_name");
        std::ostringstream Out;
        Out << Banner << "#include \"Core/RuntimeApi.hpp\"\n\nextern \"C\" {\n\n";
        for (const auto& Imp : SortedImports) {
            if (Imp.IsData) continue;
            char Hex[16];
            std::snprintf(Hex, sizeof(Hex), "%08X", Imp.Address);
            Out << "void " << ModName << "_fn_" << Hex << "(CPUState* Cpu) {\n"
                << "    SplatPortEngine::Runtime::Dispatch(Cpu, 0x" << Hex << "u);\n"
                << "}\n\n";
        }
        Out << "} // extern \"C\"\n";
        if (!Utils::WriteFileIfChanged((Root / "PltStubs.cpp").string(), Out.str(), OutError)) return false;
        Written.push_back("PltStubs.cpp");
    }
    return true;
}

} // namespace SplatPortEngine::Recompiler::Manifest
