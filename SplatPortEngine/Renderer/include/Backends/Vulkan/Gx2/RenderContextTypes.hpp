#pragma once

#include "Gx2/R700Types.hpp"
#include "Backends/Vulkan/Gx2/RenderBindingTypes.hpp"
#include "Backends/Vulkan/Gx2/RenderTargetTypes.hpp"

#include <array>
#include <cstdint>
#include <vector>

namespace SplatPortEngine::Renderer::Backends::Gx2 {

struct NativeContextSnapshot {
    std::array<ColorTarget*, 8> ColorTargets{};
    DepthTarget* DepthTargetPtr{nullptr};
    std::array<ColorImageKey, 8> ColorTargetKeys{};
    ColorImageKey DepthTargetKey{};
    std::array<BoundTexture, 96> BoundTextures{};
    std::array<std::array<uint32_t, 3>, 32> AttribBuffers{};
    std::array<std::array<std::array<uint32_t, 2>, 16>, 2> UniformBlocks{};
    uint32_t VertexShader{0};
    uint32_t PixelShader{0};
    uint32_t FetchShader{0};
    uint32_t CurVsAttribs{0};
    bool VertexFromRegs{false};
    bool PixelFromRegs{false};
};

struct FetchShaderInfo {
    std::vector<Renderer::Gx2::R700FetchAttribute> Attributes;
    std::vector<uint8_t> Program;
    uint64_t Revision{0};
    uint64_t ExactHash{0};
    uint64_t ExactHashRevision{0};
};

struct RenderCounters {
    uint64_t Draws{0};
    uint64_t FramebufferBinds{0};
    uint64_t TextureUploads{0};
    uint64_t TextureHashes{0};
    uint64_t AliasProbes{0};
    uint64_t TextureEntrySearches{0};
    uint64_t ImageViewSearches{0};
    uint64_t UniformLookups{0};
    uint64_t UniformUploads{0};
    uint64_t UniformBufferUploads{0};
    uint64_t VertexUploads{0};
    uint64_t ProgramsLinked{0};
    uint64_t ProgramsReused{0};
    uint64_t Pipelines{0};
    uint64_t RenderingInstances{0};
};

} // namespace SplatPortEngine::Renderer::Backends::Gx2
