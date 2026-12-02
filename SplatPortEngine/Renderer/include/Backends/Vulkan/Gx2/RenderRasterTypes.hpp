#pragma once

#include "Backends/Vulkan/Gx2/RenderTargetTypes.hpp"

#include <array>
#include <cstdint>

namespace SplatPortEngine::Renderer::Backends::Gx2 {

struct StencilFace {
    VkCompareOp Func{VK_COMPARE_OP_ALWAYS};
    uint32_t Ref{0};
    uint32_t Mask{0xFFu};
    VkStencilOp Fail{VK_STENCIL_OP_KEEP};
    VkStencilOp ZFail{VK_STENCIL_OP_KEEP};
    VkStencilOp ZPass{VK_STENCIL_OP_KEEP};
    uint32_t WriteMask{0xFFu};

    bool operator==(const StencilFace&) const = default;
};

struct TargetBlendState {
    VkBlendFactor SrcRgb{VK_BLEND_FACTOR_ONE};
    VkBlendFactor DstRgb{VK_BLEND_FACTOR_ZERO};
    VkBlendFactor SrcAlpha{VK_BLEND_FACTOR_ONE};
    VkBlendFactor DstAlpha{VK_BLEND_FACTOR_ZERO};
    VkBlendOp EqRgb{VK_BLEND_OP_ADD};
    VkBlendOp EqAlpha{VK_BLEND_OP_ADD};

    bool operator==(const TargetBlendState&) const = default;
};

struct RasterState {
    bool DepthTest{false};
    bool DepthWrite{true};
    VkCompareOp DepthFunc{VK_COMPARE_OP_LESS};
    bool StencilTest{false};
    StencilFace Front{};
    StencilFace Back{};
    bool Cull{false};
    VkCullModeFlags CullFace{VK_CULL_MODE_BACK_BIT};
    VkFrontFace FrontFace{VK_FRONT_FACE_COUNTER_CLOCKWISE};
    bool Blend{false};
    uint8_t BlendMask{0};
    uint8_t LogicOp{0xCCu};
    std::array<TargetBlendState, 8> TargetBlends{};
    std::array<float, 4> BlendColor{};
    std::array<uint8_t, 8> ColorMask{15, 15, 15, 15, 15, 15, 15, 15};
    bool AlphaToCoverage{false};
    float PointSize{1.0f};
    bool PrimitiveRestart{false};
    uint32_t RestartIndex{0};
    std::array<int32_t, 4> Viewport{0, 0, 0, 0};
    std::array<double, 2> DepthRange{0.0, 1.0};
    bool ClipUpperLeft{false};
    bool ScissorTest{false};
    std::array<int32_t, 4> Scissor{0, 0, 0, 0};
    bool PolygonOffsetFill{false};
    bool PolygonOffsetLine{false};
    bool PolygonOffsetPoint{false};
    float OffsetFactor{0.0f};
    float OffsetUnits{0.0f};
    float OffsetClamp{0.0f};
    std::array<float, 4> ClearColor{};
    double ClearDepth{1.0};
    uint32_t ClearStencil{0};
};

struct FramebufferState {
    std::array<ColorTarget*, 8> Colors{};
    DepthTarget* Depth{nullptr};
    bool DepthOnly{false};
    bool Valid{false};

    bool operator==(const FramebufferState& Other) const = default;
};

} // namespace SplatPortEngine::Renderer::Backends::Gx2
