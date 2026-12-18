#include "Backends/Vulkan/Gx2/Gx2EngineApi.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkShader.hpp"
#include "Gx2/RenderApi.hpp"
#include "Gx2/Surface.hpp"
#include "Gx2/SurfaceLayout.hpp"
#include "Gx2/WriteWatch.hpp"
#include "Ui/DisplaySettings.hpp"
#include "Utils/Binary.hpp"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <thread>
#include <tuple>
#include <vector>

namespace SplatPortEngine::Tests {

namespace AsyncShaderCompileTestsDetail {

struct ScopedAsyncSetting {
    bool Prev;
    explicit ScopedAsyncSetting(bool Value)
        : Prev(Renderer::Ui::GetDisplayConfig().AsyncShaderCompile.exchange(Value, std::memory_order_relaxed)) {}
    ~ScopedAsyncSetting() {
        Renderer::Ui::GetDisplayConfig().AsyncShaderCompile.store(Prev, std::memory_order_relaxed);
    }
};

void InitLinearRgbaDesc(std::vector<uint8_t>& Mem, uint32_t Addr, uint32_t ImageAddr, uint32_t W, uint32_t H,
                        uint32_t TileMode) {
    namespace Surf = Renderer::Gx2::SurfaceOffset;
    namespace Cb = Renderer::Gx2::ColorBufferOffset;
    Utils::WriteBe32(Mem, Addr + Surf::Dim, 1u);
    Utils::WriteBe32(Mem, Addr + Surf::Width, W);
    Utils::WriteBe32(Mem, Addr + Surf::Height, H);
    Utils::WriteBe32(Mem, Addr + Surf::Depth, 1u);
    Utils::WriteBe32(Mem, Addr + Surf::MipLevels, 1u);
    Utils::WriteBe32(Mem, Addr + Surf::Format, Renderer::Gx2::SurfaceFormat::UnormR8G8B8A8);
    Utils::WriteBe32(Mem, Addr + Surf::Use, 2u);
    Utils::WriteBe32(Mem, Addr + Surf::ImageSize, W * H * 4u);
    Utils::WriteBe32(Mem, Addr + Surf::Image, ImageAddr);
    Utils::WriteBe32(Mem, Addr + Surf::TileMode, TileMode);
    Utils::WriteBe32(Mem, Addr + Surf::Pitch, W);
    Utils::WriteBe32(Mem, Addr + Cb::ViewNumSlices, 1u);
}

void BuildSolidColorShaders(std::vector<uint8_t>& Mem, uint32_t VsAddr, uint32_t VsCodeAddr, uint32_t PsAddr,
                            uint32_t PsCodeAddr) {
    Utils::WriteLe32(Mem, VsCodeAddr + 0u, (1u << 15) | (1u << 13) | 60u);
    Utils::WriteLe32(Mem, VsCodeAddr + 4u, (0x28u << 23) | (1u << 21) | (3u << 9) | (2u << 6) | (1u << 3) | 0u);
    Utils::WriteBe32(Mem, VsAddr + 0x0Cu, 1u);
    Utils::WriteBe32(Mem, VsAddr + 0x40u, 1u);
    Utils::WriteBe32(Mem, VsAddr + 0x44u, 1u);
    Utils::WriteBe32(Mem, VsAddr + 0xD0u, 8u);
    Utils::WriteBe32(Mem, VsAddr + 0xD4u, VsCodeAddr);
    Utils::WriteBe32(Mem, VsAddr + 0x104u, 1u);

    Utils::WriteLe32(Mem, PsCodeAddr + 0u, 2u);
    Utils::WriteLe32(Mem, PsCodeAddr + 4u, (8u << 26) | (3u << 18));
    Utils::WriteLe32(Mem, PsCodeAddr + 8u, 0u);
    Utils::WriteLe32(Mem, PsCodeAddr + 12u, (0x28u << 23) | (1u << 21) | (3u << 9) | (2u << 6) | (1u << 3) | 0u);
    for (uint32_t C = 0u; C < 4u; ++C) {
        Utils::WriteLe32(Mem, PsCodeAddr + 16u + C * 8u, 128u | (C << 10) | (C == 3u ? 0x80000000u : 0u));
        Utils::WriteLe32(Mem, PsCodeAddr + 20u + C * 8u, (1u << 4) | (0x19u << 7) | (C << 29));
    }
    Utils::WriteBe32(Mem, PsAddr + 0x00u, 1u);
    Utils::WriteBe32(Mem, PsAddr + 0x04u, 2u);
    Utils::WriteBe32(Mem, PsAddr + 0x94u, 0xFu);
    Utils::WriteBe32(Mem, PsAddr + 0xA4u, 48u);
    Utils::WriteBe32(Mem, PsAddr + 0xA8u, PsCodeAddr);
}

struct AsyncDrawHarness {
    static constexpr uint32_t CbAddr = 0x1000u;
    static constexpr uint32_t DbAddr = 0x1400u;
    static constexpr uint32_t DstSurfAddr = 0x1800u;
    static constexpr uint32_t VsAddr = 0x2000u;
    static constexpr uint32_t VsCodeAddr = 0x3000u;
    static constexpr uint32_t PsAddr = 0x4000u;
    static constexpr uint32_t PsCodeAddr = 0x5000u;
    static constexpr uint32_t FsAddr = 0x6000u;
    static constexpr uint32_t StreamsAddr = 0x6100u;
    static constexpr uint32_t VboAddr = 0x8000u;
    static constexpr uint32_t UboAddr = 0x9000u;
    static constexpr uint32_t CbImgAddr = 0x100000u;
    static constexpr uint32_t DstImgAddr = 0x200000u;
    static constexpr uint32_t DbImgAddr = 0x300000u;

    std::vector<uint8_t> Mem;

    AsyncDrawHarness(uint32_t Width, uint32_t Height, bool BindDepth) : Mem(0x400000u, 0u) {
        using namespace Renderer::Backends::Gx2;
        InitLinearRgbaDesc(Mem, CbAddr, CbImgAddr, Width, Height, 16u);
        InitLinearRgbaDesc(Mem, DstSurfAddr, DstImgAddr, Width, Height, 16u);
        if (BindDepth) {
            InitLinearRgbaDesc(Mem, DbAddr, DbImgAddr, Width, Height, 16u);
            Utils::WriteBe32(Mem, DbAddr + Renderer::Gx2::SurfaceOffset::Format,
                             Renderer::Gx2::SurfaceFormat::FloatD32);
            Utils::WriteBe32(Mem, DbAddr + Renderer::Gx2::SurfaceOffset::Use, 4u);
        }
        BuildSolidColorShaders(Mem, VsAddr, VsCodeAddr, PsAddr, PsCodeAddr);

        SetColorBuffer(CbAddr, Mem.data(), nullptr, 0u);
        SetDepthBuffer(BindDepth ? DbAddr : 0u, Mem.data(), nullptr);
        SetTargetChannelMasks(0xFFFFFFFFu);
        ClearColorBuffer(CbAddr, Mem.data(), 0.0f, 0.0f, 0.0f, 1.0f);

        Utils::WriteBe32(Mem, StreamsAddr + 0u, 1u);
        Utils::WriteBe32(Mem, StreamsAddr + 4u, 0u);
        Utils::WriteBe32(Mem, StreamsAddr + 8u, 0u);
        Utils::WriteBe32(Mem, StreamsAddr + 12u, 0x813u);
        Utils::WriteBe32(Mem, StreamsAddr + 24u, 0x00010203u);
        Utils::WriteBe32(Mem, StreamsAddr + 28u, 3u);
        SaveFetchShader(FsAddr, 1u, StreamsAddr, Mem.data());
        SetActiveFetchShader(FsAddr);

        const std::array<float, 12> Verts{
            -1.0f, -1.0f, 0.0f, 1.0f, 3.0f, -1.0f, 0.0f, 1.0f, -1.0f, 3.0f, 0.0f, 1.0f,
        };
        for (uint32_t I = 0u; I < Verts.size(); ++I) Utils::WriteBeFloat(Mem, VboAddr + I * 4u, Verts[I]);
        SetAttribBuffer(0u, VboAddr, uint32_t(Verts.size() * 4u), 16u);

        SetViewport(0.0f, 0.0f, float(Width), float(Height), 0.0f, 1.0f);
        SetScissor(0u, 0u, Width, Height);
        SetPolygonControl(0u, false, false);
        SetDepthStencilControl(false, false, 7u);
        SetBlendControl(false, 1u, 0u, 0u, 1u, 0u, 0u);
        SetVertexShader(VsAddr, Mem.data());
        SetPixelShader(PsAddr, Mem.data());

        Utils::WriteLeFloat(Mem, UboAddr + 0u, 0.0f);
        Utils::WriteLeFloat(Mem, UboAddr + 4u, 1.0f);
        Utils::WriteLeFloat(Mem, UboAddr + 8u, 0.0f);
        Utils::WriteLeFloat(Mem, UboAddr + 12u, 1.0f);
        SetUniformBlock(true, 0u, UboAddr, 16u, Mem.data());
    }

    std::array<uint8_t, 4> ReadTopLeftDstPixel() {
        using namespace Renderer::Backends::Gx2;
        FinishRenderer();
        CopySurface(Mem.data() + CbAddr, 0u, 0u, Mem.data() + DstSurfAddr, 0u, 0u, Mem.data());
        return {Mem[DstImgAddr + 0u], Mem[DstImgAddr + 1u], Mem[DstImgAddr + 2u], Mem[DstImgAddr + 3u]};
    }
};

} // namespace AsyncShaderCompileTestsDetail

using namespace AsyncShaderCompileTestsDetail;

TEST_CASE("Async shader and pipeline compile skips draws until ready then renders cleanly",
          "[renderer][vulkan][async]") {
    using namespace Renderer::Backends::Gx2;

    if (!Renderer::Vulkan::IsDeviceReady() && !Renderer::Vulkan::InitDevice(nullptr, true)) {
        SKIP("No Vulkan ICD available");
    }
    ShutdownRenderer();
    InitRenderer();
    Renderer::Gx2::WriteWatchEndBatch();

    ScopedAsyncSetting AsyncGuard(true);
    AsyncDrawHarness Harness(512u, 480u, true);

    const uint64_t SkippedBefore = Renderer::Vulkan::GetAsyncSkippedDrawCount();
    const uint64_t DrawsBefore = Internal::Counters().Draws;

    // First draw on a depth-backed >=512x480 target triggers async compile and skips without blocking.
    DrawArrays(4u, 3u, 0u, Harness.Mem.data(), 1u, 0u);
    REQUIRE(Renderer::Vulkan::GetAsyncSkippedDrawCount() > SkippedBefore);
    REQUIRE(Internal::Counters().Draws == DrawsBefore);

    // Poll frames until both shader program and Vulkan graphics pipeline finish compiling.
    const auto Deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (Internal::Counters().Draws == DrawsBefore && std::chrono::steady_clock::now() < Deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        DrawArrays(4u, 3u, 0u, Harness.Mem.data(), 1u, 0u);
    }

    REQUIRE(Internal::Counters().Draws > DrawsBefore);
    REQUIRE(Renderer::Vulkan::GetPendingShaderCompileCount() == 0u);
    REQUIRE(Harness.ReadTopLeftDstPixel() == std::array<uint8_t, 4>{0u, 255u, 0u, 255u});
    REQUIRE(Renderer::Vulkan::GetValidationErrorCount() == 0u);
    Renderer::Gx2::FlushPerfFrame();
    ShutdownRenderer();
}

TEST_CASE("Async shader compile stays synchronous for precompute and non-depth passes", "[renderer][vulkan][async]") {
    using namespace Renderer::Backends::Gx2;

    if (!Renderer::Vulkan::IsDeviceReady() && !Renderer::Vulkan::InitDevice(nullptr, true)) {
        SKIP("No Vulkan ICD available");
    }
    for (const auto& Cfg :
         std::array<std::tuple<uint32_t, uint32_t, bool>, 2>{{{16u, 16u, false}, {512u, 512u, true}}}) {
        ShutdownRenderer();
        InitRenderer();
        Renderer::Gx2::WriteWatchEndBatch();

        ScopedAsyncSetting AsyncGuard(true);
        AsyncDrawHarness Harness(std::get<0>(Cfg), std::get<1>(Cfg), std::get<2>(Cfg));

        const uint64_t SkippedBefore = Renderer::Vulkan::GetAsyncSkippedDrawCount();
        const uint64_t DrawsBefore = Internal::Counters().Draws;

        DrawArrays(4u, 3u, 0u, Harness.Mem.data(), 1u, 0u);
        REQUIRE(Renderer::Vulkan::GetAsyncSkippedDrawCount() == SkippedBefore);
        REQUIRE(Internal::Counters().Draws == DrawsBefore + 1u);
        REQUIRE(Harness.ReadTopLeftDstPixel() == std::array<uint8_t, 4>{0u, 255u, 0u, 255u});
        REQUIRE(Renderer::Vulkan::GetValidationErrorCount() == 0u);
        Renderer::Gx2::FlushPerfFrame();
        ShutdownRenderer();
    }
}

TEST_CASE("DisplayConfig persists async_shader_compile setting", "[renderer][ui][settings]") {
    namespace Fs = std::filesystem;
    const Fs::path TempIni = Fs::temp_directory_path() / "splatport_async_display_cfg_test.ini";
    std::error_code Ec;
    Fs::remove(TempIni, Ec);

    auto& Cfg = Renderer::Ui::GetDisplayConfig();
    const bool Prev = Cfg.AsyncShaderCompile.load(std::memory_order_relaxed);
    Cfg.AsyncShaderCompile.store(false, std::memory_order_relaxed);
    Renderer::Ui::SaveDisplayConfig(TempIni.string());

    Cfg.AsyncShaderCompile.store(true, std::memory_order_relaxed);
    Renderer::Ui::LoadDisplayConfig(TempIni.string());
    REQUIRE_FALSE(Cfg.AsyncShaderCompile.load(std::memory_order_relaxed));

    Cfg.AsyncShaderCompile.store(Prev, std::memory_order_relaxed);
    Fs::remove(TempIni, Ec);
}

} // namespace SplatPortEngine::Tests
