#pragma once

#include <cstdint>
#include <string>

namespace SplatPortEngine::Recompiler::Analysis {

struct FunctionHint {
    uint32_t Address{0};
    std::string Name{};
    bool Force{false};
};

struct FunctionBoundary {
    uint32_t Start{0};
    uint32_t End{0};
    std::string Name{};
    bool IsImport{false};
    std::string ImportModule{};
};

struct DiscoveryStats {
    uint32_t FromExports{0};
    uint32_t FromSymbols{0};
    uint32_t FromCallTargets{0};
    uint32_t FromHints{0};
    uint32_t FromPrologues{0};
    uint32_t PreStackPrologues{0};
    uint32_t PostStackPrologues{0};
    uint32_t FromDataPtrs{0};
    uint32_t FromCodePtrRelocs{0};
    uint32_t FromTailCallbacks{0};
    uint32_t FromBackwardLeafThunks{0};
    uint32_t FromCorroboratedEntries{0};
    uint32_t Total{0};
};

} // namespace SplatPortEngine::Recompiler::Analysis
