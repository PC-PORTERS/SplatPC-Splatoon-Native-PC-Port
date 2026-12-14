#include "Cli/ManifestCmd.hpp"
#include "Core/RpxModule.hpp"
#include "Utils.hpp"
#include <cstdlib>
#include <fstream>

namespace SplatPortEngine::Recompiler::Cli {

bool LoadAnalyzerEntries(const std::string& Path, std::set<uint32_t>& OutEntries, bool Verbose) {
    std::ifstream Stream(Path);
    if (!Stream) {
        Utils::TraceLog(Utils::LogLevel::Error, "Recompiler", "Cannot read analyzer entries %s", Path.c_str());
        return false;
    }
    for (std::string Line; std::getline(Stream, Line);) {
        const auto At = Line.rfind(" at ");
        const std::string Hex = At == std::string::npos ? Line : Line.substr(At + 4);
        if (Hex.empty() || Hex[0] == '#') continue;
        try {
            OutEntries.insert(static_cast<uint32_t>(std::stoul(Hex, nullptr, 16)));
        } catch (...) {}
    }
    if (Verbose)
        Utils::TraceLog(Utils::LogLevel::Info, "Recompiler", "Loaded %zu analyzer entries for corroboration",
                        OutEntries.size());
    return true;
}

bool LoadExtraHooks(const std::string& Path, std::set<uint32_t>& OutHooked) {
    std::ifstream Stream(Path);
    if (!Stream) {
        Utils::TraceLog(Utils::LogLevel::Error, "Recompiler", "Cannot read hooks %s", Path.c_str());
        return false;
    }
    for (std::string Line; std::getline(Stream, Line);) {
        const auto Hex = Line.substr(0, Line.find_first_of("# \t\r"));
        if (Hex.empty()) continue;
        try {
            OutHooked.insert(static_cast<uint32_t>(std::stoul(Hex, nullptr, 16)));
        } catch (...) {
            Utils::TraceLog(Utils::LogLevel::Error, "Recompiler", "Invalid hook address: %s", Line.c_str());
            return false;
        }
    }
    return true;
}

int HandleInspectCommands(const CliOptions& Opts, const Core::Rpx::RpxModule& Rpx) {
    if (Opts.CommandKind == Command::Inspect) {
        Utils::TraceStream(Utils::LogLevel::Info, nullptr)
            << "Module: " << Rpx.Name << "\nEntry point: " << Utils::FormatHex32(Rpx.EntryPoint)
            << "\nSDA: " << Utils::FormatHex32(Rpx.FileInfo.SdaBase)
            << "\nSDA2: " << Utils::FormatHex32(Rpx.FileInfo.Sda2Base) << "\nSections: " << Rpx.Sections.size()
            << "\nSymbols: " << Rpx.Symbols.size() << "\nImports: " << Rpx.Imports.size()
            << "\nExports: " << Rpx.Exports.size() << "\nRelocations: " << Rpx.Relocations.size();
        return EXIT_SUCCESS;
    }
    if (Opts.CommandKind == Command::ListSymbols) {
        for (const auto& Sym : Rpx.Symbols)
            Utils::TraceStream(Utils::LogLevel::Info, nullptr) << Utils::FormatHex32(Sym.Address) << "  " << Sym.Name;
        return EXIT_SUCCESS;
    }
    if (Opts.CommandKind == Command::ListSections) {
        for (const auto& Sec : Rpx.Sections)
            Utils::TraceStream(Utils::LogLevel::Info, nullptr)
                << Sec.Name << "  addr=" << Utils::FormatHex32(Sec.Address)
                << "  size=" << Utils::FormatHex32(Sec.Size);
        return EXIT_SUCCESS;
    }
    if (Opts.CommandKind == Command::ListExports) {
        for (const auto& Exp : Rpx.Exports)
            Utils::TraceStream(Utils::LogLevel::Info, nullptr) << Utils::FormatHex32(Exp.Address) << "  " << Exp.Name;
        return EXIT_SUCCESS;
    }
    if (Opts.CommandKind == Command::ListImports) {
        for (const auto& Imp : Rpx.Imports)
            Utils::TraceStream(Utils::LogLevel::Info, nullptr)
                << Imp.FromModule << "!" << Imp.Name << "  stub=" << Utils::FormatHex32(Imp.StubAddress);
        return EXIT_SUCCESS;
    }
    return -1;
}

} // namespace SplatPortEngine::Recompiler::Cli
