#include "Gx2/BlendState.hpp"
#include "Gx2/FrameInterp.hpp"
#include "Gx2/Perf.hpp"
#include "Gx2/ShaderTranslator.hpp"
#include "Backends/Vulkan/CompileQueue.hpp"
#include "Backends/Vulkan/Gx2/SamplerAnisotropy.hpp"
#include "Backends/Vulkan/Gx2/VkTextureViewFormat.hpp"
#include "Backends/Vulkan/Resolution.hpp"
#include "Backends/Vulkan/VkDebugDiag.hpp"
#include "Gx2/SurfaceLayout.hpp"

#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <vector>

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
    REQUIRE_FALSE(TranslateGx2VertexShader(ShortBytecode, Regs, {}, 0u, false).Ok);
    REQUIRE_FALSE(TranslateGx2PixelShader(ShortBytecode, Regs).Ok);
    REQUIRE_FALSE(TranslateGx2PixelShader(ShortBytecode, Regs, false).Ok);
    REQUIRE_FALSE(TranslateGx2Program(ShortBytecode, ShortBytecode, Regs, {}, 0u, false).Vertex.Ok);

    const char* Vs = "#version 450\nlayout(location = 0) out vec4 passColor;\nvoid main(){}\n";
    const std::string Gs = BuildRectGeometryShader(Vs, false);
    REQUIRE(Gs.find("triangle_strip") != std::string::npos);
    REQUIRE(Gs.find("EmitVertex()") != std::string::npos);
    REQUIRE(Gs.find("splat_rect_passColor") != std::string::npos);
    const std::string QuadGs = BuildRectGeometryShader(Vs, true);
    REQUIRE(QuadGs.find("lines_adjacency") != std::string::npos);
}

TEST_CASE("GX2 vertex shader translator uses all fetch attributes regardless of NumAttribs", "[renderer][shader]") {
    using namespace Renderer::Gx2;

    std::array<uint32_t, 0x10000> Regs{};
    Regs[0xA0E0u] = 0u;
    std::fill(Regs.begin() + 0xA0E1u, Regs.begin() + 0xA100u, 0xFFu);

    // Minimal little-endian R700 VS: EXPORT_DONE POS0=(0,0,0,1), END_OF_PROGRAM=1.
    const uint32_t Words[2] = {(1u << 13) | 60u, (0x28u << 23) | (1u << 21) | (5u << 9) | (4u << 6) | (4u << 3) | 4u};
    std::array<uint8_t, 8> VsBytes{};
    std::memcpy(VsBytes.data(), Words, sizeof(VsBytes));

    R700FetchAttribute Attr{};
    Attr.Semantic = 0u;
    Attr.Buffer = 0u;
    Attr.Format = 0x0Au; // FMT_32_32_32_FLOAT
    const std::array<R700FetchAttribute, 1> Attrs{Attr};

    const auto LargerCount = TranslateGx2VertexShader(VsBytes, Regs, Attrs, 9u);
    REQUIRE(LargerCount.Ok);
    REQUIRE(LargerCount.Info.AttributeLocations[0] >= 0);

    const auto ZeroCount = TranslateGx2VertexShader(VsBytes, Regs, Attrs, 0u);
    REQUIRE(ZeroCount.Ok);
    REQUIRE(ZeroCount.Info.AttributeLocations[0] >= 0);
}

TEST_CASE("GX2 surface layout computes mip offsets and 1D layouts", "[renderer][gx2]") {
    using namespace Renderer::Gx2;

    SurfaceDesc MipDesc{};
    MipDesc.Dim = 1u;
    MipDesc.Width = 256u;
    MipDesc.Height = 256u;
    MipDesc.Depth = 1u;
    MipDesc.Levels = 4u;
    MipDesc.Format = 0x0000001Au;
    MipDesc.TileMode = 0u;
    const auto MipLayout = CalcSurfaceLayout(MipDesc);
    REQUIRE(MipLayout.has_value());
    REQUIRE(MipLayout->Levels == 4u);
    REQUIRE(MipLayout->MipOffsets[1] > 0u);
    REQUIRE(MipLayout->MipOffsets[2] > MipLayout->MipOffsets[1]);

    SurfaceDesc OneD{};
    OneD.Dim = 0u;
    OneD.Width = 128u;
    OneD.Height = 1u;
    OneD.Depth = 1u;
    OneD.Levels = 1u;
    OneD.Format = 0x0000001Au;
    OneD.TileMode = 0u;
    const auto OneDLayout = CalcSurfaceLayout(OneD);
    REQUIRE(OneDLayout.has_value());
    REQUIRE(OneDLayout->ImageSize > 0u);
}

TEST_CASE("Vulkan texture component swizzle adjustment and signed integer detection", "[renderer][vulkan]") {
    using namespace Renderer::Backends::Gx2::Internal;

    // R8, BC4, BC5 and A2B10G10R10 keep GX2 CompMap selectors intact.
    REQUIRE(AdjustTextureCompSel(0x0001u, 0u) == 0u);
    REQUIRE(AdjustTextureCompSel(0x0001u, 1u) == 1u);
    REQUIRE(AdjustTextureCompSel(0x0034u, 3u) == 3u);
    REQUIRE(AdjustTextureCompSel(0x0234u, 4u) == 4u);
    REQUIRE(AdjustTextureCompSel(0x0234u, 5u) == 5u);
    REQUIRE(AdjustTextureCompSel(0x0035u, 0u) == 0u);
    REQUIRE(AdjustTextureCompSel(0x0235u, 1u) == 1u);
    REQUIRE(AdjustTextureCompSel(0x0035u, 3u) == 3u);
    REQUIRE(AdjustTextureCompSel(0x0019u, 0u) == 0u);
    REQUIRE(AdjustTextureCompSel(0x0419u, 3u) == 3u);
    REQUIRE(AdjustTextureCompSel(0x0119u, 2u) == 2u);

    // Packed 1-5-5-5 swaps R and B only; packed 4-4-4-4 reverses all four channels.
    REQUIRE(AdjustTextureCompSel(0x000Au, 0u) == 2u);
    REQUIRE(AdjustTextureCompSel(0x000Au, 1u) == 1u);
    REQUIRE(AdjustTextureCompSel(0x000Au, 2u) == 0u);
    REQUIRE(AdjustTextureCompSel(0x000Au, 3u) == 3u);
    REQUIRE(AdjustTextureCompSel(0x000Au, 5u) == 5u);
    REQUIRE(AdjustTextureCompSel(0x000Bu, 0u) == 3u);
    REQUIRE(AdjustTextureCompSel(0x000Bu, 1u) == 2u);
    REQUIRE(AdjustTextureCompSel(0x000Bu, 2u) == 1u);
    REQUIRE(AdjustTextureCompSel(0x000Bu, 3u) == 0u);
    REQUIRE(AdjustTextureCompSel(0x000Bu, 4u) == 4u);

    // Standard RGBA8 UNORM keeps swizzle intact.
    REQUIRE(AdjustTextureCompSel(0x001Au, 2u) == 2u);

    REQUIRE(IsSignedIntVkFormat(VK_FORMAT_R8_SINT));
    REQUIRE(IsSignedIntVkFormat(VK_FORMAT_R16G16B16A16_SINT));
    REQUIRE(IsSignedIntVkFormat(VK_FORMAT_R32G32B32A32_SINT));
    REQUIRE_FALSE(IsSignedIntVkFormat(VK_FORMAT_R32G32B32A32_UINT));
    REQUIRE_FALSE(IsSignedIntVkFormat(VK_FORMAT_R8G8B8A8_UNORM));
}

TEST_CASE("Vulkan CompileQueue runs tasks concurrently and supports priority promotion", "[renderer][vulkan]") {
    Renderer::Vulkan::CompileQueue Queue(4u);
    std::atomic<int> Sum{0};
    std::vector<Renderer::Vulkan::CompileJob<int>> Jobs;
    for (int I = 1; I <= 32; ++I) {
        Jobs.push_back(Queue.Post(
            [I, &Sum] {
                Sum.fetch_add(I, std::memory_order_relaxed);
                return I * 2;
            },
            true));
    }
    auto Urgent = Queue.Post([] { return 999; }, false);
    REQUIRE(Queue.Get(Urgent) == 999);
    for (int I = 0; I < 32; ++I) REQUIRE(Queue.Get(Jobs[I]) == (I + 1) * 2);
    REQUIRE(Sum.load() == (32 * 33) / 2);
}

TEST_CASE("Vulkan DebugDiag records fallback diagnostics safely", "[renderer][vulkan]") {
    using namespace Renderer::Vulkan::DebugDiag;
    Reset();
    NoteDummyTexture(1u, 1u, 0u, 2u, false, false, 0x1000u, 0x1Au, 64u, 64u, "test");
    NoteDummyTexture(1u, 0u, 12u, 2u, false, true, 0u, 0u, 0u, 0u, "no_tex");
    NoteNullVertex(1u, 0u, 0, 0u, 0x0Au, 0x2000u, 128u, 16u, "test");
    NoteZeroUbo(1u, 0u, 0u, 0u, 0u, "test");
    NoteDrawSkip("test", 1u, 4u, 3u, 1u);
    NoteClear("ClearCol", 1u, true, 1u, true, 0.f, 0.f, 0.f, 1.f, 1.0, 1280u, 720u);
    NoteTargetCreate("CB", 0xF4001000u, 0x0019u, 64u, 64u, 64u, 64u, 64u);
    NoteLogicOp(1u, 0x00u, false, 1u);
    NoteFirstFormat("TexView", 0x0019u, 64u, 0x00D88000u, 64u, 64u);
    NoteFramePresent(10u, 0u, 0u);
    Reset();
    REQUIRE_FALSE(Enabled());
}

TEST_CASE("GX2 Perf snapshots and resets GPU draw count per frame", "[renderer][perf]") {
    using namespace Renderer::Gx2;

    FlushPerfFrame();
    FlushPerfFrame();
    REQUIRE(PerfLastGpuDraws.load(std::memory_order_relaxed) == 0u);

    CountGpuDraw();
    CountGpuDraw();
    CountGpuDraw();
    FlushPerfFrame();
    REQUIRE(PerfLastGpuDraws.load(std::memory_order_relaxed) == 3u);
    REQUIRE(GpuDrawCount.load(std::memory_order_relaxed) == 0u);

    CountGpuDraw();
    FlushPerfFrame();
    REQUIRE(PerfLastGpuDraws.load(std::memory_order_relaxed) == 1u);
    REQUIRE(GpuDrawCount.load(std::memory_order_relaxed) == 0u);
}

TEST_CASE("GX2 Perf flushes RenderBusy when only simple overlay is live", "[renderer][perf]") {
    using namespace Renderer::Gx2;

    constexpr size_t BusyIdx = static_cast<size_t>(PerfSlot::RenderBusy);
    constexpr size_t DrawIdx = static_cast<size_t>(PerfSlot::Draw);
    PerfNs[BusyIdx].store(0u, std::memory_order_relaxed);
    PerfNs[DrawIdx].store(0u, std::memory_order_relaxed);
    PerfLastNs[BusyIdx].store(0u, std::memory_order_relaxed);
    PerfLastNs[DrawIdx].store(0u, std::memory_order_relaxed);

    SetPerfLive(false);
    SetSimplePerfLive(true);
    REQUIRE_FALSE(IsPerfEnabled());
    REQUIRE(IsRenderBusyEnabled());

    PerfNs[BusyIdx].store(1234u, std::memory_order_relaxed);
    PerfNs[DrawIdx].store(5678u, std::memory_order_relaxed);
    FlushPerfFrame();
    REQUIRE(PerfLastNs[BusyIdx].load(std::memory_order_relaxed) == 1234u);
    REQUIRE(PerfNs[BusyIdx].load(std::memory_order_relaxed) == 0u);
    REQUIRE(PerfLastNs[DrawIdx].load(std::memory_order_relaxed) == 0u);
    REQUIRE(PerfNs[DrawIdx].load(std::memory_order_relaxed) == 5678u);

    SetPerfLive(true);
    SetSimplePerfLive(false);
    REQUIRE(IsPerfEnabled());
    REQUIRE(IsRenderBusyEnabled());

    PerfNs[BusyIdx].store(42u, std::memory_order_relaxed);
    FlushPerfFrame();
    REQUIRE(PerfLastNs[BusyIdx].load(std::memory_order_relaxed) == 42u);
    REQUIRE(PerfLastNs[DrawIdx].load(std::memory_order_relaxed) == 5678u);
    REQUIRE(PerfNs[DrawIdx].load(std::memory_order_relaxed) == 0u);

    SetPerfLive(false);
    SetSimplePerfLive(false);
    REQUIRE_FALSE(IsPerfEnabled());
    REQUIRE_FALSE(IsRenderBusyEnabled());
    PerfNs[BusyIdx].store(999u, std::memory_order_relaxed);
    FlushPerfFrame();
    REQUIRE(PerfLastNs[BusyIdx].load(std::memory_order_relaxed) == 42u);
    PerfNs[BusyIdx].store(0u, std::memory_order_relaxed);
}

TEST_CASE("GX2 8K target scaling and anisotropic filtering eligibility", "[renderer][resolution][anisotropy]") {
    using namespace Renderer::Gx2;
    using Renderer::Backends::Gx2::Anisotropy::EffectiveAnisotropy;

    const VkExtent2D Ext8k{7680u, 4320u};
    REQUIRE(ScreenTargetExtent(1280u, 720u, Ext8k).width == 7680u);
    REQUIRE(ScreenTargetExtent(1280u, 720u, Ext8k).height == 4320u);
    REQUIRE(ScreenTargetExtent(640u, 360u, Ext8k).width == 3840u);
    REQUIRE(ScreenTargetExtent(640u, 360u, Ext8k).height == 2160u);
    REQUIRE(ScreenTargetExtent(320u, 180u, Ext8k).width == 1920u);
    REQUIRE(ScreenTargetExtent(320u, 180u, Ext8k).height == 1080u);
    REQUIRE(ScreenTargetExtent(854u, 480u, Ext8k).width == 7680u);
    REQUIRE(ScreenTargetExtent(854u, 480u, Ext8k).height == 4320u);

    REQUIRE(EffectiveAnisotropy(4.0f, true, true, false, false, 0, true, 16.0f) == 4.0f);
    REQUIRE(EffectiveAnisotropy(1.0f, true, true, false, false, 16, true, 16.0f) == 16.0f);
    REQUIRE(EffectiveAnisotropy(1.0f, true, true, false, false, 16, true, 8.0f) == 8.0f);
    REQUIRE(EffectiveAnisotropy(1.0f, true, true, true, false, 16, true, 16.0f) == 1.0f);
    REQUIRE(EffectiveAnisotropy(1.0f, true, true, false, true, 16, true, 16.0f) == 1.0f);
    REQUIRE(EffectiveAnisotropy(1.0f, false, true, false, false, 16, true, 16.0f) == 1.0f);
    REQUIRE(EffectiveAnisotropy(1.0f, true, false, false, false, 16, true, 16.0f) == 1.0f);
    REQUIRE(EffectiveAnisotropy(16.0f, true, true, false, false, 16, false, 16.0f) == 1.0f);
}

} // namespace SplatPortEngine::Tests
