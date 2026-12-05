#pragma once

#include "Backends/Vulkan/Gx2/RenderTargetTypes.hpp"

#include <array>
#include <cstdint>

namespace SplatPortEngine::Renderer::Backends::Gx2 {

struct FramebufferState {
    std::array<ColorTarget*, 8> Colors{};
    DepthTarget* Depth{nullptr};
    bool DepthOnly{false};
    bool Valid{false};

    bool operator==(const FramebufferState& Other) const = default;
};

} // namespace SplatPortEngine::Renderer::Backends::Gx2
