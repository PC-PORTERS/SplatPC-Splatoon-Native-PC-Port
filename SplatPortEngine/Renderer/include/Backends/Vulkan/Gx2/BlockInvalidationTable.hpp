#pragma once

#include <algorithm>
#include <array>
#include <cstdint>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

// Tracks explicit GX2Invalidate ranges in O(1) per lookup/invalidation at 64 KiB granularity.
struct BlockInvalidationTable {
    std::array<uint32_t, 65536> Blocks{};
    uint32_t NextStamp{0};
    uint32_t GlobalEpoch{1};

    void Invalidate(uint32_t Addr, uint32_t Size) {
        if (!Size || (!Addr && Size < 0x40000000u)) return;
        if (Size >= 0x40000000u) {
            ++GlobalEpoch;
            return;
        }
        const uint32_t First = Addr >> 16;
        const uint64_t End = std::min<uint64_t>(uint64_t(Addr) + Size - 1ull, 0xFFFFFFFFull);
        const uint32_t Last = static_cast<uint32_t>(End >> 16);
        uint32_t Stamp = ++NextStamp;
        if (Stamp == 0u) {
            Blocks.fill(0u);
            ++GlobalEpoch;
            Stamp = ++NextStamp;
        }
        for (uint32_t B = First; B <= Last; ++B) Blocks[B] = Stamp;
    }

    void Reset() {
        Blocks.fill(0u);
        NextStamp = 0u;
        ++GlobalEpoch;
    }

    [[nodiscard]] uint64_t QueryStamp(uint32_t Addr, uint32_t Size) const {
        if (!Size) return uint64_t(GlobalEpoch) << 32;
        const uint32_t First = Addr >> 16;
        const uint64_t End = std::min<uint64_t>(uint64_t(Addr) + Size - 1ull, 0xFFFFFFFFull);
        const uint32_t Last = static_cast<uint32_t>(End >> 16);
        uint32_t MaxStamp = Blocks[First];
        for (uint32_t B = First + 1u; B <= Last; ++B) MaxStamp = std::max(MaxStamp, Blocks[B]);
        return (uint64_t(GlobalEpoch) << 32) | MaxStamp;
    }
};

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
