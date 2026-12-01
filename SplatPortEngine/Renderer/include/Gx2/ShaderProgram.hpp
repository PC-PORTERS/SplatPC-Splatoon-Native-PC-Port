#pragma once

#include <cstdint>
#include <span>

namespace SplatPortEngine::Renderer::Gx2 {

struct ShaderProgramInfo {
    uint32_t Address{0};
    uint32_t Size{0};
    uint32_t Mode{0};
    uint32_t AttributeCount{0};

    explicit operator bool() const { return Address != 0u && Size != 0u; }
};

ShaderProgramInfo ReadShaderProgramInfo(std::span<const uint8_t> Arena, uint32_t DescriptorAddr, bool Pixel);

} // namespace SplatPortEngine::Renderer::Gx2
