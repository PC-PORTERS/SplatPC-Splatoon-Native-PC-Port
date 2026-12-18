#include "Backends/Vulkan/Gx2/Gx2EngineApi.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/VkBufferSlab.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkHazardTracker.hpp"
#include "Backends/Vulkan/VkSync.hpp"
#include "Core/MemoryAccess.hpp"
#include "Gx2/RenderApi.hpp"
#include "Gx2/Surface.hpp"
#include "Gx2/SurfaceLayout.hpp"
#include "Gx2/WriteWatch.hpp"
#include "Ui/DisplaySettings.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstring>
#include <set>
#include <vector>

namespace SplatPortEngine::Tests {

namespace Gx2VulkanOptTestsDetail {

void WriteBe32Opt(std::vector<uint8_t>& Mem, uint32_t Addr, uint32_t Value) {
    Runtime::Write32(Mem.data(), Addr, Value);
}

void WriteLe32Opt(std::vector<uint8_t>& Mem, uint32_t Addr, uint32_t Value) {
    std::memcpy(Mem.data() + Addr, &Value, 4u);
}

void InitOptDesc(std::vector<uint8_t>& Mem, uint32_t Addr, uint32_t ImgAddr, uint32_t W, uint32_t H, bool Depth) {
    namespace Surf = Renderer::Gx2::SurfaceOffset;
    namespace Cb = Renderer::Gx2::ColorBufferOffset;
    namespace Db = Renderer::Gx2::DepthBufferOffset;
    WriteBe32Opt(Mem, Addr + Surf::Dim, 1u);
    WriteBe32Opt(Mem, Addr + Surf::Width, W);
    WriteBe32Opt(Mem, Addr + Surf::Height, H);
    WriteBe32Opt(Mem, Addr + Surf::Depth, 1u);
    WriteBe32Opt(Mem, Addr + Surf::MipLevels, 1u);
    WriteBe32Opt(Mem, Addr + Surf::Format,
                 Depth ? Renderer::Gx2::SurfaceFormat::FloatD24S8 : Renderer::Gx2::SurfaceFormat::UnormR8G8B8A8);
    WriteBe32Opt(Mem, Addr + Surf::Aa, 0u);
    WriteBe32Opt(Mem, Addr + Surf::Use, Depth ? 4u : 2u);
    WriteBe32Opt(Mem, Addr + Surf::ImageSize, W * H * 4u);
    WriteBe32Opt(Mem, Addr + Surf::Image, ImgAddr);
    WriteBe32Opt(Mem, Addr + Surf::TileMode, 0u);
    WriteBe32Opt(Mem, Addr + Surf::Pitch, W);
    WriteBe32Opt(Mem, Addr + (Depth ? Db::ViewMip : Cb::ViewMip), 0u);
    WriteBe32Opt(Mem, Addr + (Depth ? Db::ViewFirstSlice : Cb::ViewFirstSlice), 0u);
    WriteBe32Opt(Mem, Addr + (Depth ? Db::ViewNumSlices : Cb::ViewNumSlices), 1u);
}

void BuildMinimalDrawShaders(std::vector<uint8_t>& Mem, uint32_t VsAddr, uint32_t VsCodeAddr, uint32_t PsAddr,
                             uint32_t PsCodeAddr) {
    WriteLe32Opt(Mem, VsCodeAddr + 0u, (1u << 15) | (1u << 13) | 60u);
    WriteLe32Opt(Mem, VsCodeAddr + 4u, (0x28u << 23) | (1u << 21) | (3u << 9) | (2u << 6) | (1u << 3) | 0u);
    WriteBe32Opt(Mem, VsAddr + 0x0Cu, 1u);
    WriteBe32Opt(Mem, VsAddr + 0x3Cu, 0u);
    WriteBe32Opt(Mem, VsAddr + 0x40u, 1u);
    WriteBe32Opt(Mem, VsAddr + 0x44u, 1u);
    WriteBe32Opt(Mem, VsAddr + 0xD0u, 8u);
    WriteBe32Opt(Mem, VsAddr + 0xD4u, VsCodeAddr);
    WriteBe32Opt(Mem, VsAddr + 0x104u, 1u);

    WriteLe32Opt(Mem, PsCodeAddr + 0u, 2u);
    WriteLe32Opt(Mem, PsCodeAddr + 4u, (8u << 26) | (3u << 18));
    WriteLe32Opt(Mem, PsCodeAddr + 8u, 0u);
    WriteLe32Opt(Mem, PsCodeAddr + 12u, (0x28u << 23) | (1u << 21) | (3u << 9) | (2u << 6) | (1u << 3) | 0u);
    for (uint32_t Chan = 0u; Chan < 4u; ++Chan) {
        WriteLe32Opt(Mem, PsCodeAddr + 16u + Chan * 8u + 0u, 128u | (Chan << 10) | (Chan == 3u ? 0x80000000u : 0u));
        WriteLe32Opt(Mem, PsCodeAddr + 16u + Chan * 8u + 4u, (1u << 4) | (0x19u << 7) | (Chan << 29));
    }
    WriteBe32Opt(Mem, PsAddr + 0x00u, 1u);
    WriteBe32Opt(Mem, PsAddr + 0x04u, 2u);
    WriteBe32Opt(Mem, PsAddr + 0x94u, 0xFu);
    WriteBe32Opt(Mem, PsAddr + 0xA4u, 48u);
    WriteBe32Opt(Mem, PsAddr + 0xA8u, PsCodeAddr);
}

} // namespace Gx2VulkanOptTestsDetail

using namespace Gx2VulkanOptTestsDetail;

TEST_CASE("Vulkan BufferSlab coalesces freed ranges and shares a single VkBuffer across VBOs",
          "[renderer][vulkan][memory]") {
    using namespace Renderer::Vulkan;
    using namespace Renderer::Backends::Gx2;
    using namespace Renderer::Backends::Gx2::Internal;

    if (!IsDeviceReady() && !InitDevice(nullptr, true)) SKIP("No Vulkan ICD available");
    InitRenderer();
    FinishCommands();

    const uint32_t InitialSlabs = GetBufferSlabCount();
    const uint64_t InitialBytes = GetBufferSlabAllocatedBytes();
    std::array<uint8_t, 512> Payload{};
    std::fill(Payload.begin(), Payload.end(), 0x5Au);

    std::vector<SlabAlloc> Allocs;
    std::set<VkBuffer> UniqueBuffers;
    for (int I = 0; I < 64; ++I) {
        SlabAlloc A = AllocateBufferSlab(Payload.data(), 256u, 256u, 16u);
        REQUIRE(A);
        UniqueBuffers.insert(A.Buffer);
        Allocs.push_back(A);
    }
    REQUIRE(UniqueBuffers.size() == 1u);
    REQUIRE(GetBufferSlabCount() <= std::max(1u, InitialSlabs));
    REQUIRE(GetBufferSlabAllocatedBytes() >= InitialBytes + 64u * 256u);

    const uint64_t Serial = SubmitCommands(false);
    FinishCommands();
    for (auto& A : Allocs) FreeBufferSlab(A, Serial);
    REQUIRE(GetBufferSlabAllocatedBytes() == InitialBytes);

    std::vector<uint8_t> BigData(16384u, 0xA5u);
    SlabAlloc Big = AllocateBufferSlab(BigData.data(), BigData.size(), BigData.size(), 16u);
    REQUIRE(Big);
    REQUIRE(UniqueBuffers.count(Big.Buffer) == 1u);
    FreeBufferSlab(Big, GetRecordingSerial());
    FinishCommands();

    // Multiple distinct static GX2 VBOs share slab storage instead of creating per-slice VkBuffers.
    ResetVertexBufferCache();
    std::vector<uint8_t> Mem(0x20000u, 0x33u);
    std::set<VkBuffer> VboHandles;
    for (uint32_t I = 0u; I < 16u; ++I) {
        const auto Slice =
            CachedVertexBufferSlice(Mem.data(), 0x1000u + I * 0x200u, 256u, Renderer::Gx2::WriteUntracked, 16u);
        REQUIRE(Slice.Buffer != VK_NULL_HANDLE);
        VboHandles.insert(Slice.Buffer);
    }
    REQUIRE(VboHandles.size() == 1u);
    REQUIRE(GetValidationErrorCount() == 0u);
}

TEST_CASE("Vulkan kept-depth framebuffer merges passes across depth test toggles", "[renderer][vulkan][perf]") {
    using namespace Renderer::Backends::Gx2;
    using namespace Renderer::Backends::Gx2::Internal;

    if (!Renderer::Vulkan::IsDeviceReady() && !Renderer::Vulkan::InitDevice(nullptr, true))
        SKIP("No Vulkan ICD available");
    InitRenderer();
    const bool PrevAsync = Renderer::Ui::GetDisplayConfig().AsyncShaderCompile.exchange(false);
    struct RestoreAsyncGuard {
        bool Prev;
        ~RestoreAsyncGuard() { Renderer::Ui::GetDisplayConfig().AsyncShaderCompile.store(Prev); }
    } RestoreAsync{PrevAsync};
    Renderer::Gx2::WriteWatchEndBatch();

    std::vector<uint8_t> Mem(0x40000u, 0u);
    InitOptDesc(Mem, 0x1000u, 0x10000u, 32u, 32u, false);
    InitOptDesc(Mem, 0x1200u, 0x14000u, 32u, 32u, true);
    InitOptDesc(Mem, 0x1400u, 0x18000u, 16u, 16u, true);
    BuildMinimalDrawShaders(Mem, 0x2000u, 0x3000u, 0x4000u, 0x5000u);

    const std::array<std::pair<uint32_t, uint32_t>, 6> FetchWords{
        {{0u, 1u}, {4u, 0u}, {8u, 0u}, {12u, 0x813u}, {24u, 0x00010203u}, {28u, 3u}}};
    for (const auto [Off, Val] : FetchWords) WriteBe32Opt(Mem, 0x6100u + Off, Val);
    SaveFetchShader(0x6000u, 1u, 0x6100u, Mem.data());
    SetActiveFetchShader(0x6000u);

    const std::array<float, 12> Tri{-1.f, -1.f, 0.5f, 1.f, 3.f, -1.f, 0.5f, 1.f, -1.f, 3.f, 0.5f, 1.f};
    for (uint32_t I = 0u; I < Tri.size(); ++I) {
        uint32_t Bits = 0u;
        std::memcpy(&Bits, &Tri[I], 4u);
        WriteBe32Opt(Mem, 0x8000u + I * 4u, Bits);
    }
    SetAttribBuffer(0u, 0x8000u, uint32_t(Tri.size() * 4u), 16u);
    SetVertexShader(0x2000u, Mem.data());
    SetPixelShader(0x4000u, Mem.data());
    SetUniformBlock(true, 0u, 0x9000u, 16u, Mem.data());
    SetColorBuffer(0x1000u, Mem.data(), nullptr, 0u);
    SetDepthBuffer(0x1200u, Mem.data(), nullptr);
    SetTargetChannelMasks(0xFFFFFFFFu);
    SetViewport(0.f, 0.f, 32.f, 32.f, 0.f, 1.f);
    SetScissor(0u, 0u, 32u, 32u);
    SetPolygonControl(0u, false, false);
    SetBlendControl(false, 1u, 0u, 0u, 1u, 0u, 0u);

    FinishRenderer();
    const uint64_t PassesBefore = Counters().RenderingInstances;
    SetDepthStencilControl(true, true, 7u);
    REQUIRE(State().Framebuffer.Depth != nullptr);
    DrawArrays(4u, 3u, 0u, Mem.data(), 1u, 0u);

    // Toggling depth test off with matching depth dimensions keeps Depth bound in the same renderpass.
    SetDepthStencilControl(false, false, 7u);
    REQUIRE(State().Framebuffer.Depth != nullptr);
    DrawArrays(4u, 3u, 0u, Mem.data(), 1u, 0u);

    SetDepthStencilControl(true, false, 7u);
    DrawArrays(4u, 3u, 0u, Mem.data(), 1u, 0u);
    EndRendering();

    REQUIRE(Counters().RenderingInstances == PassesBefore + 1u);

    // Mismatched depth buffer stays detached when both depth and stencil tests are disabled.
    SetDepthBuffer(0x1400u, Mem.data(), nullptr);
    SetDepthStencilControl(false, false, 7u);
    REQUIRE(State().Framebuffer.Depth == nullptr);
    FinishRenderer();
    REQUIRE(Renderer::Vulkan::GetValidationErrorCount() == 0u);
}

TEST_CASE("Vulkan per-image hazard tracking avoids barriers across independent targets", "[renderer][vulkan][sync]") {
    using namespace Renderer::Vulkan;

    if (!IsDeviceReady() && !InitDevice(nullptr, true)) SKIP("No Vulkan ICD available");
    FinishCommands();

    Image A{};
    Image B{};
    ImageDesc Desc{};
    Desc.Width = 16u;
    Desc.Height = 16u;
    Desc.Format = VK_FORMAT_R8G8B8A8_UNORM;
    Desc.Usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    REQUIRE(CreateImage(A, Desc));
    REQUIRE(CreateImage(B, Desc));

    SyncPrologueIfDirty();
    const uint64_t BarriersStart = GetBarrierCount();
    NoteImageWriteStage(A, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
    SyncImageForRead(B, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    REQUIRE(GetBarrierCount() == BarriersStart);

    // First sampled read of dirty image A emits exactly one barrier; repeated read reuses sync state.
    SyncImageForRead(A, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    REQUIRE(GetBarrierCount() == BarriersStart + 1u);
    SyncImageForRead(A, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    REQUIRE(GetBarrierCount() == BarriersStart + 1u);

    DestroyImage(A);
    DestroyImage(B);
    FinishCommands();
    REQUIRE(GetValidationErrorCount() == 0u);
}

TEST_CASE("Vulkan ring residency handles slab sentinel and device caps prefer pipeline robustness",
          "[renderer][vulkan][memory]") {
    using namespace Renderer::Vulkan;
    if (!IsDeviceReady() && !InitDevice(nullptr, true)) SKIP("No Vulkan ICD available");
    UploadSpan SlabSentinel{};
    SlabSentinel.ChunkId = UINT64_MAX;
    REQUIRE(IsUploadSpanResident(SlabSentinel));
    REQUIRE_FALSE(KeepUploadSpanAlive(SlabSentinel));
    const auto& Caps = GetCaps();
    if (Caps.PipelineRobustness) REQUIRE_FALSE(Caps.RobustBufferAccess);
}

} // namespace SplatPortEngine::Tests
