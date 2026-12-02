#pragma once

// GX2 bytecode to GLSL translation.
#include "Gx2/R700Types.hpp"
#include "Gx2/R700VulkanInterface.hpp"

#include <cstdint>
#include <span>
#include <string>

namespace SplatPortEngine::Renderer::Gx2 {

struct ShaderStageGlsl {
    std::string Source;
    R700TranslationInfo Info{};
    bool Ok{false};
};

struct ShaderProgramGlsl {
    ShaderStageGlsl Vertex{};
    ShaderStageGlsl Pixel{};
};

ShaderStageGlsl TranslateGx2VertexShader(std::span<const uint8_t> Bytecode, std::span<const uint32_t> ContextRegisters,
                                         std::span<const R700FetchAttribute> Attributes, uint32_t NumAttribs,
                                         bool NativeNegativeOneToOne = true);

ShaderStageGlsl TranslateGx2PixelShader(std::span<const uint8_t> Bytecode, std::span<const uint32_t> ContextRegisters,
                                        bool NativeNegativeOneToOne = true);

ShaderProgramGlsl TranslateGx2Program(std::span<const uint8_t> VertexBytecode, std::span<const uint8_t> PixelBytecode,
                                      std::span<const uint32_t> ContextRegisters,
                                      std::span<const R700FetchAttribute> Attributes, uint32_t NumAttribs,
                                      bool NativeNegativeOneToOne = true);

// Builds the blit geometry shader used for Rect draws from a translated vertex source.
std::string BuildRectGeometryShader(const char* VertexSource, bool Quad = false);

} // namespace SplatPortEngine::Renderer::Gx2
