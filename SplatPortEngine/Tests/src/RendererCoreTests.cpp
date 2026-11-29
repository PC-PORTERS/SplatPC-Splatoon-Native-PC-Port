#include "Gx2/BlendState.hpp"
#include "Gx2/FrameInterp.hpp"
#include "Gx2/ShaderTranslator.hpp"
#include "Backends/Vulkan/Resolution.hpp"
#include "Gx2/SurfaceLayout.hpp"

#include <catch2/catch_test_macros.hpp>

namespace SplatPortEngine::Tests {

TEST_CASE("GX2 surface layout and color blend state", "[renderer][gx2]") {
    using namespace Renderer::Gx2;

    SurfaceDesc Desc{};
    Desc.Dim = 1u;
    Desc.Width = 1280u;
    Desc.Height = 720u;
    Desc.Depth = 1u;
    Desc.Levels = 1u;
    Desc.Format = 0x0000001Au; // RGBA8 UNORM
    Desc.TileMode = 0u;        // LinearSpecial / default
    const auto Layout = CalcSurfaceLayout(Desc);
    REQUIRE(Layout.has_value());
    REQUIRE(Layout->ImageSize >= 1280u * 720u * 4u);
    REQUIRE(Layout->Pitch >= 1280u);

    ColorBlendState Blend;
    Blend.SetColorControl(1u, 1u);
    Blend.SetBlendControl(0u, 4u, 5u, 0u, 0u, 0u, 0u, 0u);
    REQUIRE(Blend.BlendTarget0());
    REQUIRE(Blend.ColorWrite);
    REQUIRE(Blend.Target0.SrcAlpha == 4u);
    REQUIRE(Blend.Target0.DstAlpha == 5u);
}

TEST_CASE("GX2 resolution scaling and frame interpolation toggles", "[renderer][resolution]") {
    using namespace Renderer::Gx2;

    const VkExtent2D Display{2560u, 1440u};
    const VkExtent2D Scaled = ScreenTargetExtent(1280u, 720u, Display);
    REQUIRE(Scaled.width == 2560u);
    REQUIRE(Scaled.height == 1440u);

    const VkExtent2D Mip = ScreenTargetExtent(640u, 360u, Display);
    REQUIRE(Mip.width == 1280u);
    REQUIRE(Mip.height == 720u);

    const int32_t Rect[4] = {0, 0, 640, 360};
    const VkRect2D Scissor = ResolutionScissor(Rect, Display, {2.0f, 2.0f});
    REQUIRE(Scissor.extent.width == 1280u);
    REQUIRE(Scissor.extent.height == 720u);

    FrameInterp::SetPlazaMode(true);
    REQUIRE(FrameInterp::IsPlazaMode());
    FrameInterp::SetWanted(false);
    REQUIRE_FALSE(FrameInterp::IsReplaying());
}

TEST_CASE("GX2 shader translator rejects bad input and builds rect geometry", "[renderer][shader]") {
    using namespace Renderer::Gx2;

    const std::array<uint32_t, 0x10000> Regs{};
    const std::array<uint8_t, 8> ShortBytecode{};
    REQUIRE_FALSE(TranslateGx2VertexShader(ShortBytecode, Regs, {}, 0u).Ok);
    REQUIRE_FALSE(TranslateGx2PixelShader(ShortBytecode, Regs).Ok);
    REQUIRE_FALSE(TranslateGx2Program(ShortBytecode, ShortBytecode, Regs, {}, 0u).Vertex.Ok);

    const char* Vs = "#version 450\nlayout(location = 0) out vec4 passColor;\nvoid main(){}\n";
    const std::string Gs = BuildRectGeometryShader(Vs, false);
    REQUIRE(Gs.find("triangle_strip") != std::string::npos);
    REQUIRE(Gs.find("EmitVertex()") != std::string::npos);
    REQUIRE(Gs.find("splat_rect_passColor") != std::string::npos);
    const std::string QuadGs = BuildRectGeometryShader(Vs, true);
    REQUIRE(QuadGs.find("lines_adjacency") != std::string::npos);
}

} // namespace SplatPortEngine::Tests
