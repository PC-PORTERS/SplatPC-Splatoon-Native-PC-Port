#pragma once

#include "Collector.hpp"

#include <array>
#include <span>
#include <utility>
#include <vector>

namespace SplatPortEngine::Tools::CachePrepare::Detail {

struct Gfx2Vs {
    bool Valid{false};
    bool SkipGs{false};
    bool HasStreamout{false};
    bool HasVs12Shadow{false};
    std::array<uint8_t, 0x134> Desc{};
    std::vector<std::pair<uint32_t, uint32_t>> Samplers;
    std::vector<Renderer::Gx2::R700FetchAttribute> Attributes;
    std::vector<Renderer::Gx2::R700FetchAttribute> RankedAttributes;
    std::span<const uint8_t> Bytecode;
};

struct Gfx2Ps {
    bool Valid{false};
    std::array<uint8_t, 0xE8> Desc{};
    std::vector<std::pair<uint32_t, uint32_t>> Samplers;
    std::span<const uint8_t> Bytecode;
};

size_t ParseGfx2BlockContainer(std::span<const uint8_t> Data, size_t StartOff, bool IsParticle,
                               std::vector<Gfx2Vs>& Vss, std::vector<Gfx2Ps>& Pss);

} // namespace SplatPortEngine::Tools::CachePrepare::Detail
