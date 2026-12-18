#include "Backends/Vulkan/Gx2/Gx2EngineApi.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Core/MemoryAccess.hpp"
#include "Gx2/RenderApi.hpp"
#include "Gx2/Surface.hpp"
#include "Gx2/SurfaceLayout.hpp"
#include "Gx2/WriteWatch.hpp"
#include "Ui/DisplaySettings.hpp"
#include "Utils/Binary.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstring>
#include <vector>

namespace SplatPortEngine::Tests {

namespace Gx2VulkanDrawTestsDetail {

using Utils::WriteBe32;
using Utils::WriteLe32;

void WriteBeF32(std::vector<uint8_t>& Mem, uint32_t Addr, float Value) {
    Utils::WriteBeFloat(Mem, Addr, Value);
}

void WriteLeF32(std::vector<uint8_t>& Mem, uint32_t Addr, float Value) {
    Utils::WriteLeFloat(Mem, Addr, Value);
}

void InitSurfaceDesc(std::vector<uint8_t>& Mem, uint32_t Addr, uint32_t ImageAddr, uint32_t W, uint32_t H,
                     uint32_t SurfaceTileMode) {
    namespace Surf = Renderer::Gx2::SurfaceOffset;
    namespace Cb = Renderer::Gx2::ColorBufferOffset;
    Renderer::Gx2::SurfaceDesc Sd{};
    Sd.Dim = 1u;
    Sd.Width = W;
    Sd.Height = H;
    Sd.Depth = 1u;
    Sd.Levels = 1u;
    Sd.Format = Renderer::Gx2::SurfaceFormat::UnormR8G8B8A8;
    Sd.Use = 2u;
    Sd.TileMode = SurfaceTileMode;
    const auto Layout = Renderer::Gx2::CalcSurfaceLayout(Sd);
    REQUIRE(Layout.has_value());
    WriteBe32(Mem, Addr + Surf::Dim, 1u);
    WriteBe32(Mem, Addr + Surf::Width, W);
    WriteBe32(Mem, Addr + Surf::Height, H);
    WriteBe32(Mem, Addr + Surf::Depth, 1u);
    WriteBe32(Mem, Addr + Surf::MipLevels, 1u);
    WriteBe32(Mem, Addr + Surf::Format, Renderer::Gx2::SurfaceFormat::UnormR8G8B8A8);
    WriteBe32(Mem, Addr + Surf::Aa, 0u);
    WriteBe32(Mem, Addr + Surf::Use, 2u);
    WriteBe32(Mem, Addr + Surf::ImageSize, SurfaceTileMode == 16u ? (W * H * 4u) : Layout->ImageSize);
    WriteBe32(Mem, Addr + Surf::Image, ImageAddr);
    WriteBe32(Mem, Addr + Surf::TileMode, SurfaceTileMode == 16u ? 16u : Layout->TileMode);
    WriteBe32(Mem, Addr + Surf::Pitch, SurfaceTileMode == 16u ? W : Layout->Pitch);
    WriteBe32(Mem, Addr + Cb::ViewMip, 0u);
    WriteBe32(Mem, Addr + Cb::ViewFirstSlice, 0u);
    WriteBe32(Mem, Addr + Cb::ViewNumSlices, 1u);
}

// VS: reads R1 (SQ_VTX_SEMANTIC_0 = 1) -> EXPORT_DONE POS0 = R1.xyzw.
// PS: CF0 ALU (addr=2, count=4, bank0=0) MOV R0.xyzw = KC0[0].xyzw; CF1 EXPORT_DONE PIX0 = R0.xyzw.
void BuildVertexAndUboColorShaders(std::vector<uint8_t>& Mem, uint32_t VsAddr, uint32_t VsCodeAddr, uint32_t PsAddr,
                                   uint32_t PsCodeAddr) {
    // VS CF0: EXPORT_DONE POS0 from R1 (rwGpr=1, type=1, base=60, end=1, swiz=0,1,2,3).
    const uint32_t VsWord0 = (1u << 15) | (1u << 13) | 60u;
    const uint32_t VsWord1 = (0x28u << 23) | (1u << 21) | (3u << 9) | (2u << 6) | (1u << 3) | 0u;
    WriteLe32(Mem, VsCodeAddr + 0u, VsWord0);
    WriteLe32(Mem, VsCodeAddr + 4u, VsWord1);
    WriteBe32(Mem, VsAddr + 0x0Cu, 1u); // numOutputs / SPI_VS_OUT_CONFIG
    WriteBe32(Mem, VsAddr + 0x3Cu, 0u); // SQ_VTX_SEMANTIC_CLEAR
    WriteBe32(Mem, VsAddr + 0x40u, 1u); // SQ_VTX_SEMANTIC count = 1
    WriteBe32(Mem, VsAddr + 0x44u, 1u); // SQ_VTX_SEMANTIC_0 = semantic 1 (R1)
    WriteBe32(Mem, VsAddr + 0xD0u, 8u);
    WriteBe32(Mem, VsAddr + 0xD4u, VsCodeAddr);
    WriteBe32(Mem, VsAddr + 0x104u, 1u);

    // PS CF0: ALU addr=2, count=4 (count-1 = 3), cBank0Index=0.
    const uint32_t CfAluW0 = 2u;
    const uint32_t CfAluW1 = (8u << 26) | (3u << 18);
    // PS CF1: EXPORT_DONE PIX0 from R0 (rwGpr=0, type=0, base=0, end=1, swiz=0,1,2,3).
    const uint32_t CfExpW0 = 0u;
    const uint32_t CfExpW1 = (0x28u << 23) | (1u << 21) | (3u << 9) | (2u << 6) | (1u << 3) | 0u;
    WriteLe32(Mem, PsCodeAddr + 0u, CfAluW0);
    WriteLe32(Mem, PsCodeAddr + 4u, CfAluW1);
    WriteLe32(Mem, PsCodeAddr + 8u, CfExpW0);
    WriteLe32(Mem, PsCodeAddr + 12u, CfExpW1);

    // 4 ALU OP2 MOV instructions in one group reading KC0[0].{x,y,z,w} into R0.{x,y,z,w}.
    for (uint32_t Chan = 0u; Chan < 4u; ++Chan) {
        uint32_t AluW0 = 128u | (Chan << 10);
        if (Chan == 3u) AluW0 |= 0x80000000u; // last in group
        const uint32_t AluW1 = (1u << 4) | (0x19u << 7) | (Chan << 29);
        WriteLe32(Mem, PsCodeAddr + 16u + Chan * 8u + 0u, AluW0);
        WriteLe32(Mem, PsCodeAddr + 16u + Chan * 8u + 4u, AluW1);
    }
    WriteBe32(Mem, PsAddr + 0x00u, 1u);   // SQ_PGM_RESOURCES_PS (num GPRs = 1)
    WriteBe32(Mem, PsAddr + 0x04u, 2u);   // SQ_PGM_EXPORTS_PS (1 color export)
    WriteBe32(Mem, PsAddr + 0x94u, 0xFu); // CB_SHADER_MASK (target 0 RGBA)
    WriteBe32(Mem, PsAddr + 0xA4u, 48u);  // PS code size
    WriteBe32(Mem, PsAddr + 0xA8u, PsCodeAddr);
}

std::array<uint8_t, 4> ReadBackPixel(std::vector<uint8_t>& Mem, uint32_t SrcSurfAddr, uint32_t DstSurfAddr,
                                     uint32_t DstImgAddr) {
    using namespace Renderer::Backends::Gx2;
    FinishRenderer();
    CopySurface(Mem.data() + SrcSurfAddr, 0u, 0u, Mem.data() + DstSurfAddr, 0u, 0u, Mem.data());
    return {Mem[DstImgAddr + 0u], Mem[DstImgAddr + 1u], Mem[DstImgAddr + 2u], Mem[DstImgAddr + 3u]};
}

} // namespace Gx2VulkanDrawTestsDetail

using namespace Gx2VulkanDrawTestsDetail;

TEST_CASE("Vulkan GX2 clears and draws real shaders with VBO and UBO readback", "[renderer][vulkan][draw]") {
    using namespace Renderer::Backends::Gx2;

    if (!Renderer::Vulkan::IsDeviceReady() && !Renderer::Vulkan::InitDevice(nullptr, true)) {
        SKIP("No Vulkan ICD available");
    }
    InitRenderer();
    const bool PrevAsync = Renderer::Ui::GetDisplayConfig().AsyncShaderCompile.exchange(false);
    struct RestoreAsyncGuard {
        bool Prev;
        ~RestoreAsyncGuard() { Renderer::Ui::GetDisplayConfig().AsyncShaderCompile.store(Prev); }
    } RestoreAsync{PrevAsync};
    Renderer::Gx2::WriteWatchEndBatch();

    constexpr uint32_t Size = 16u;
    constexpr uint32_t CbAddr = 0x1000u;
    constexpr uint32_t CbImgAddr = 0x10000u;
    constexpr uint32_t DstSurfAddr = 0x1800u;
    constexpr uint32_t DstImgAddr = 0x14000u;
    constexpr uint32_t VsAddr = 0x2000u;
    constexpr uint32_t VsCodeAddr = 0x3000u;
    constexpr uint32_t PsAddr = 0x4000u;
    constexpr uint32_t PsCodeAddr = 0x5000u;
    constexpr uint32_t FsAddr = 0x6000u;
    constexpr uint32_t StreamsAddr = 0x6100u;
    constexpr uint32_t VboAddr = 0x8000u;
    constexpr uint32_t UboAddr = 0x9000u;

    std::vector<uint8_t> Mem(0x40000u, 0u);
    InitSurfaceDesc(Mem, CbAddr, CbImgAddr, Size, Size, 0u);
    InitSurfaceDesc(Mem, DstSurfAddr, DstImgAddr, Size, Size, 16u);
    BuildVertexAndUboColorShaders(Mem, VsAddr, VsCodeAddr, PsAddr, PsCodeAddr);

    SetColorBuffer(CbAddr, Mem.data(), nullptr, 0u);
    REQUIRE(Internal::State().CbMap.size() >= 1u);
    SetDepthBuffer(0u, Mem.data(), nullptr);
    SetTargetChannelMasks(0u);
    ClearColorBuffer(CbAddr, Mem.data(), 0.25f, 0.50f, 0.75f, 1.0f);
    SetTargetChannelMasks(0xFFFFFFFFu);

    auto Cleared = ReadBackPixel(Mem, CbAddr, DstSurfAddr, DstImgAddr);
    REQUIRE(Cleared == std::array<uint8_t, 4>{64u, 128u, 191u, 255u});

    // ClearColor ignores ColorWrite == false on the bound attachment.
    SetScissor(0u, 0u, Size, Size);
    SetColorWrite(false);
    ClearColor(0.0f, 0.0f, 1.0f, 1.0f);
    SetColorWrite(true);
    auto BlueCleared = ReadBackPixel(Mem, CbAddr, DstSurfAddr, DstImgAddr);
    REQUIRE(BlueCleared == std::array<uint8_t, 4>{0u, 0u, 255u, 255u});

    // FetchShader: attribute 0 unbacked in slot 0 (Semantic 0), attribute 1 in slot 1 (Semantic 1 = position).
    WriteBe32(Mem, StreamsAddr + 0u, 0u);
    WriteBe32(Mem, StreamsAddr + 4u, 0u);
    WriteBe32(Mem, StreamsAddr + 8u, 0u);
    WriteBe32(Mem, StreamsAddr + 12u, 0x813u); // FLOAT_32_32_32_32
    WriteBe32(Mem, StreamsAddr + 24u, 0x00010203u);
    WriteBe32(Mem, StreamsAddr + 28u, 3u);

    WriteBe32(Mem, StreamsAddr + 32u + 0u, 1u);      // semantic 1
    WriteBe32(Mem, StreamsAddr + 32u + 4u, 1u);      // buffer slot 1
    WriteBe32(Mem, StreamsAddr + 32u + 8u, 0u);      // offset 0
    WriteBe32(Mem, StreamsAddr + 32u + 12u, 0x813u); // FMT_32_32_32_32_FLOAT
    WriteBe32(Mem, StreamsAddr + 32u + 24u, 0x00010203u);
    WriteBe32(Mem, StreamsAddr + 32u + 28u, 3u);
    SaveFetchShader(FsAddr, 2u, StreamsAddr, Mem.data());
    SetActiveFetchShader(FsAddr);

    // Big-endian fullscreen triangle vertices in buffer slot 1.
    const std::array<float, 12> Verts{
        -1.0f, -1.0f, 0.0f, 1.0f, 3.0f, -1.0f, 0.0f, 1.0f, -1.0f, 3.0f, 0.0f, 1.0f,
    };
    for (uint32_t I = 0u; I < Verts.size(); ++I) WriteBeF32(Mem, VboAddr + I * 4u, Verts[I]);
    SetAttribBuffer(0u, 0u, 0u, 16u); // NoVbo on slot 0
    SetAttribBuffer(1u, VboAddr, uint32_t(Verts.size() * 4u), 16u);

    SetViewport(0.0f, 0.0f, float(Size), float(Size), 0.0f, 1.0f);
    SetPolygonControl(0u, false, false);
    SetDepthStencilControl(false, false, 7u);
    SetBlendControl(false, 1u, 0u, 0u, 1u, 0u, 0u);
    SetVertexShader(VsAddr, Mem.data());
    SetPixelShader(PsAddr, Mem.data());

    // First draw: red UBO at UboAddr.
    WriteLeF32(Mem, UboAddr + 0u, 1.0f);
    WriteLeF32(Mem, UboAddr + 4u, 0.0f);
    WriteLeF32(Mem, UboAddr + 8u, 0.0f);
    WriteLeF32(Mem, UboAddr + 12u, 1.0f);
    SetUniformBlock(true, 0u, UboAddr, 16u, Mem.data());
    DrawArrays(4u, 3u, 0u, Mem.data(), 1u, 0u);
    auto RedPx = ReadBackPixel(Mem, CbAddr, DstSurfAddr, DstImgAddr);
    REQUIRE(RedPx == std::array<uint8_t, 4>{255u, 0u, 0u, 255u});

    // Second draw: mutate UboAddr to green outside batch and verify UniformCache re-uploads.
    WriteLeF32(Mem, UboAddr + 0u, 0.0f);
    WriteLeF32(Mem, UboAddr + 4u, 1.0f);
    WriteLeF32(Mem, UboAddr + 8u, 0.0f);
    WriteLeF32(Mem, UboAddr + 12u, 1.0f);
    DrawArrays(4u, 3u, 0u, Mem.data(), 1u, 0u);
    auto GreenPx = ReadBackPixel(Mem, CbAddr, DstSurfAddr, DstImgAddr);
    REQUIRE(GreenPx == std::array<uint8_t, 4>{0u, 255u, 0u, 255u});

    // ContinuedDraw must still flush dynamic state changes (e.g. SetPolygonControl) between same-pipeline draws.
    WriteLeF32(Mem, UboAddr + 0u, 0.0f);
    WriteLeF32(Mem, UboAddr + 4u, 0.0f);
    WriteLeF32(Mem, UboAddr + 8u, 1.0f);
    WriteLeF32(Mem, UboAddr + 12u, 1.0f);
    SetPolygonControl(0u, true, false);
    DrawArrays(4u, 3u, 0u, Mem.data(), 1u, 0u);
    SetPolygonControl(0u, false, true);
    DrawArrays(4u, 3u, 0u, Mem.data(), 1u, 0u);
    auto BluePx = ReadBackPixel(Mem, CbAddr, DstSurfAddr, DstImgAddr);
    REQUIRE(BluePx == std::array<uint8_t, 4>{0u, 0u, 255u, 255u});
    REQUIRE(Renderer::Vulkan::GetValidationErrorCount() == 0u);
}

} // namespace SplatPortEngine::Tests
