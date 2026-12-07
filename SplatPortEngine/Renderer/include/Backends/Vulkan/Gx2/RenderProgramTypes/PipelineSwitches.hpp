#pragma once

#include <cstdint>

namespace SplatPortEngine::Renderer::Backends::Gx2 {

struct PipelineSwitches {
    bool Discard{false};
    bool HalfZ{false};
    bool ZClip{true};
    uint8_t LogicOp{0xCCu};
};

} // namespace SplatPortEngine::Renderer::Backends::Gx2
