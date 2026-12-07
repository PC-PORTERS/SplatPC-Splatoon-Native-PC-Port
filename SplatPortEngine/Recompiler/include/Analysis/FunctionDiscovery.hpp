#pragma once

#include "Analysis/FunctionDiscoveryAudit.hpp"
#include "Core/Linker.hpp"
#include "Core/RpxModule.hpp"
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace SplatPortEngine::Recompiler::Analysis {

class FunctionDiscovery {
public:
    explicit FunctionDiscovery(const Core::Rpx::RpxModule& Module, const Core::Linker::Linker& Linker,
                               DiscoveryConfig Config = {});

    std::vector<FunctionBoundary> Discover();
    void AddHint(FunctionHint Hint);
    const DiscoveryStats& Stats() const noexcept { return StatsValue; }

private:
    void ScanCalls(uint32_t Start, uint32_t End);
    void ScanPrologues();
    void ScanDataPointers();
    void ScanCodePointerRelocations();
    void ScanFramelessCallbacks();
    void ScanAddressTakenTailCallbacks();
    void ScanAddressTakenBackwardLeafThunks();
    void ScanCorroboratedEntries();

    bool IsIsolatedLeaf(uint32_t Addr, const std::set<uint32_t>& BranchTargets) const;
    void AddCandidate(uint32_t Addr, std::string Name, bool Force = false);
    bool IsValidCodeAddr(uint32_t Addr) const noexcept;

    const Core::Rpx::RpxModule& Module;
    const Core::Linker::Linker& LinkerRef;
    DiscoveryConfig Config;
    std::set<uint32_t> Candidates;
    std::set<uint32_t> CrossFunctionTails;
    std::unordered_map<uint32_t, std::string> Names;
    DiscoveryStats StatsValue{};

    friend struct DiscoveryAccessor;
};

} // namespace SplatPortEngine::Recompiler::Analysis
