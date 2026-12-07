#pragma once

#include <cstdint>
#include <type_traits>

namespace SplatPortEngine::Tools::CachePrepare {

enum class WarmTag : uint32_t { Program = 1u, Masks = 2u };

struct ExactReads {
    uint32_t VsParameterMask{0};
    uint32_t VsTextureMask{0};
    uint32_t PsTextureMask{0};
};

struct WarmProgramRecord {
    uint64_t Key{0};
    uint32_t Rect{0};
    uint32_t Points{0};
};

struct WarmMasksRecord {
    uint64_t Base{0};
    ExactReads Reads{};
};

static_assert(std::is_trivially_copyable_v<WarmProgramRecord> && std::is_trivially_copyable_v<WarmMasksRecord>);

} // namespace SplatPortEngine::Tools::CachePrepare
