#pragma once

#include "Manifest/ManifestTarget.hpp"

#include <cstdint>
#include <string>

namespace SplatPortEngine::Recompiler::Manifest {

inline constexpr const char* FormatVersion = "splatport-manifest/1";

struct ImportEntry {
    std::string Module;
    std::string Symbol;
    uint32_t Address{};
    bool IsData{false};
};

struct FunctionEntry {
    uint32_t Address{};
    bool Force{false};
    bool Corroborate{false};
};

struct PatchEntry {
    uint32_t Address{};
    std::string Instruction;
};

} // namespace SplatPortEngine::Recompiler::Manifest
