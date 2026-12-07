#pragma once

#include "Analysis/FunctionDiscoveryTypes.hpp"
#include <cstdint>
#include <functional>
#include <set>
#include <string>
#include <vector>

namespace SplatPortEngine::Recompiler::Analysis {

struct FrameAudit {
    uint32_t Entry{0};
    uint32_t Stack{0};
    uint32_t Pc{0};
    std::string Reason{};
    bool Accepted{false};
};

struct ThunkAudit {
    uint32_t Entry{0};
    uint32_t PointerPc{0};
    uint32_t Pc{0};
    std::string Reason{};
    bool Accepted{false};
};

struct DiscoveryConfig {
    bool FollowCalls{true};
    bool FollowBranchTargets{true};
    bool AnalyzeSymbolTable{true};
    bool AnalyzeExports{true};
    bool AnalyzeImports{true};
    uint32_t MaxFunctionSize{1024 * 1024};
    std::vector<FunctionHint> Hints{};
    std::set<uint32_t> AnalyzerEntries{};
    bool DiscoverReferencedEntries{false};
    std::function<void(const FrameAudit&)> FrameAuditCallback{};
    std::function<void(const ThunkAudit&)> ThunkAuditCallback{};
};

} // namespace SplatPortEngine::Recompiler::Analysis
