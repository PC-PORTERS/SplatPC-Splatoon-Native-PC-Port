#include "Analysis/FunctionDiscovery.hpp"

namespace SplatPortEngine::Recompiler::Analysis {

FunctionDiscovery::FunctionDiscovery(const Core::Rpx::RpxModule& Module, const Core::Linker::Linker& Linker,
                                     DiscoveryConfig Config)
    : Module(Module), LinkerRef(Linker), Config(std::move(Config)) {}

void FunctionDiscovery::AddHint(FunctionHint Hint) {
    AddCandidate(Hint.Address, std::move(Hint.Name), Hint.Force);
}

void FunctionDiscovery::AddCandidate(uint32_t Addr, std::string Name, bool Force) {
    if (!Force && !IsValidCodeAddr(Addr)) return;
    Candidates.insert(Addr);
    if (!Name.empty() && Names.find(Addr) == Names.end()) Names[Addr] = std::move(Name);
}

bool FunctionDiscovery::IsValidCodeAddr(uint32_t Addr) const noexcept {
    return Module.IsCodeAddr(Addr) && (Addr & 3u) == 0;
}

std::vector<FunctionBoundary> FunctionDiscovery::Discover() {
    if (Module.EntryPoint != 0) AddCandidate(Module.EntryPoint, "_start");

    if (Config.AnalyzeExports) {
        for (const auto& Exp : Module.Exports) {
            if (!Exp.IsData) {
                AddCandidate(Exp.Address, Exp.Name);
                ++StatsValue.FromExports;
            }
        }
    }

    if (Config.AnalyzeSymbolTable) {
        for (const auto& Sym : Module.Symbols) {
            if (Sym.IsFunction() && Sym.Address != 0) {
                AddCandidate(Sym.Address, Sym.Name);
                ++StatsValue.FromSymbols;
            }
        }
    }

    for (const auto& Hint : Config.Hints) {
        AddCandidate(Hint.Address, Hint.Name, Hint.Force);
        ++StatsValue.FromHints;
    }

    ScanPrologues();
    ScanDataPointers();

    if (Config.FollowCalls) {
        std::set<uint32_t> Scanned;
        bool FoundNew = true;
        while (FoundNew) {
            FoundNew = false;
            std::vector<uint32_t> ToScan;
            for (uint32_t Addr : Candidates) {
                if (Scanned.insert(Addr).second) {
                    ToScan.push_back(Addr);
                    FoundNew = true;
                }
            }
            for (uint32_t Entry : ToScan) {
                const auto* Sec = Module.SectionAtAddr(Entry);
                if (!Sec || !Sec->IsExecutable()) continue;
                ScanCalls(Entry, Sec->Address + Sec->Size);
            }
        }
    }

    ScanCodePointerRelocations();
    ScanFramelessCallbacks();
    ScanAddressTakenTailCallbacks();
    ScanAddressTakenBackwardLeafThunks();
    ScanCorroboratedEntries();
    if (!CrossFunctionTails.empty()) ScanAddressTakenTailCallbacks();

    std::vector<FunctionBoundary> Result;
    Result.reserve(Candidates.size());
    for (uint32_t Addr : Candidates) {
        FunctionBoundary Boundary;
        Boundary.Start = Addr;
        Boundary.End = 0;
        if (auto It = Names.find(Addr); It != Names.end()) Boundary.Name = It->second;
        Result.push_back(std::move(Boundary));
    }

    StatsValue.Total = static_cast<uint32_t>(Result.size());
    return Result;
}

} // namespace SplatPortEngine::Recompiler::Analysis
