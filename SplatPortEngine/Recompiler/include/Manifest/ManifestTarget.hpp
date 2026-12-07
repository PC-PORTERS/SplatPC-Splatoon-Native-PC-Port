#pragma once

#include <cstdint>
#include <vector>

namespace SplatPortEngine::Recompiler::Manifest {

struct BranchTableEntry {
    uint32_t Base{};
    std::vector<uint32_t> Targets;
};

} // namespace SplatPortEngine::Recompiler::Manifest
