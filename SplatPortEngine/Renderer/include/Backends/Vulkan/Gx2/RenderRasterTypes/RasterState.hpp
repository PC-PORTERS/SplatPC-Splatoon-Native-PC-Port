#pragma once

#include "Gx2/R700VulkanInterface.hpp"
#include "Backends/Vulkan/Gx2/RenderRasterTypes/StencilFace.hpp"
#include "Backends/Vulkan/Gx2/RenderRasterTypes/TargetBlendState.hpp"

#include <array>
#include <cstdint>

namespace SplatPortEngine::Renderer::Backends::Gx2 {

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

} // namespace SplatPortEngine::Renderer::Backends::Gx2
