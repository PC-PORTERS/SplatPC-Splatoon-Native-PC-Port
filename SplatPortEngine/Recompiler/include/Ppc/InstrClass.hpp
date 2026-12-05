#pragma once

#include <cstdint>

namespace SplatPortEngine::Recompiler::Ppc {

enum class InstrClass : uint8_t {
    Unknown,
    Integer,
    Float,
    Load,
    Store,
    LoadMultiple,
    StoreMultiple,
    Branch,
    System,
    CacheControl,
    Rotate,
    AltiVec,
    Paired,
};

} // namespace SplatPortEngine::Recompiler::Ppc
