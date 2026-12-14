#include "Backends/Vulkan/Gx2/Gx2EngineApi.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkHazardTracker.hpp"
#include "Backends/Vulkan/VkImages.hpp"
#include "Backends/Vulkan/VkMemory.hpp"
#include "Backends/Vulkan/VkSync.hpp"
#include "Core/MemoryAccess.hpp"
#include "Gx2/AsyncContext.hpp"
#include "Gx2/RenderApi.hpp"
#include "Gx2/Surface.hpp"

#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <cstring>
#include <memory>
#include <vector>

namespace SplatPortEngine::Tests {

namespace Gx2VulkanSyncOptTestsDetail {

void WriteBe32Sync(std::vector<uint8_t>& Mem, uint32_t Addr, uint32_t Value) {
    Runtime::Write32(Mem.data(), Addr, Value);
}

void InitColorTargetDesc(std::vector<uint8_t>& Mem, uint32_t CbAddr, uint32_t ImageAddr, uint32_t W, uint32_t H) {
    using namespace Renderer::Gx2::SurfaceOffset;
    using namespace Renderer::Gx2::ColorBufferOffset;
    WriteBe32Sync(Mem, CbAddr + Dim, 1u);
    WriteBe32Sync(Mem, CbAddr + Width, W);
    WriteBe32Sync(Mem, CbAddr + Height, H);
    WriteBe32Sync(Mem, CbAddr + Depth, 1u);
    WriteBe32Sync(Mem, CbAddr + MipLevels, 1u);
    WriteBe32Sync(Mem, CbAddr + Format, Renderer::Gx2::SurfaceFormat::UnormR8G8B8A8);
    WriteBe32Sync(Mem, CbAddr + Aa, 0u);
    WriteBe32Sync(Mem, CbAddr + Use, 2u);
    WriteBe32Sync(Mem, CbAddr + ImageSize, W * H * 4u);
    WriteBe32Sync(Mem, CbAddr + Image, ImageAddr);
    WriteBe32Sync(Mem, CbAddr + TileMode, 0u);
    WriteBe32Sync(Mem, CbAddr + Pitch, W);
    WriteBe32Sync(Mem, CbAddr + ViewMip, 0u);
    WriteBe32Sync(Mem, CbAddr + ViewFirstSlice, 0u);
    WriteBe32Sync(Mem, CbAddr + ViewNumSlices, 1u);
}

} // namespace Gx2VulkanSyncOptTestsDetail

using namespace Gx2VulkanSyncOptTestsDetail;

TEST_CASE("FlushRenderer avoids mid-pass submit splits unless ended unsubmitted queries exist",
          "[renderer][vulkan][sync]") {
    using namespace Renderer::Backends::Gx2;
    using namespace Renderer::Backends::Gx2::Internal;

    if (!Renderer::Vulkan::IsDeviceReady() && !Renderer::Vulkan::InitDevice(nullptr, true))
        SKIP("No Vulkan ICD available");
    InitRenderer();
    FinishRenderer();

    std::vector<uint8_t> Mem(0x40000u, 0u);
    InitColorTargetDesc(Mem, 0x1000u, 0x10000u, 16u, 16u);
    SetColorBuffer(0x1000u, Mem.data(), nullptr, 0u);
    SetDepthBuffer(0u, Mem.data(), nullptr);
    SetTargetChannelMasks(0xFFFFFFFFu);

    REQUIRE(EnsureRendering(false));
    REQUIRE(IsRenderingActive());

    const uint64_t SubmitsBefore = Renderer::Vulkan::GetSubmissionCount();
    FlushRenderer();
    REQUIRE(IsRenderingActive());
    REQUIRE(Renderer::Vulkan::GetSubmissionCount() == SubmitsBefore);

    QueryBegin(0u, 0x2000u, Mem.data());
    QueryEnd(0u, 0x2000u, Mem.data());
    REQUIRE(HasEndedUnsubmittedQueries());

    FlushRenderer();
    REQUIRE_FALSE(IsRenderingActive());
    REQUIRE(Renderer::Vulkan::GetSubmissionCount() == SubmitsBefore + 1u);
    REQUIRE_FALSE(HasEndedUnsubmittedQueries());

    FinishRenderer();
    ShutdownQueries();
    REQUIRE(Renderer::Vulkan::GetValidationErrorCount() == 0u);
}

TEST_CASE("NoteImageTransferWrite restricts hazard barrier to transfer read on target image only",
          "[renderer][vulkan][sync]") {
    using namespace Renderer::Vulkan;

    if (!IsDeviceReady() && !InitDevice(nullptr, true)) SKIP("No Vulkan ICD available");
    FinishCommands();

    Image Src{};
    Image Independent{};
    ImageDesc Desc{};
    Desc.Width = 16u;
    Desc.Height = 16u;
    Desc.Format = VK_FORMAT_R8G8B8A8_UNORM;
    Desc.Usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    REQUIRE(CreateImage(Src, Desc));
    REQUIRE(CreateImage(Independent, Desc));

    SyncPrologueIfDirty();
    const uint64_t BarriersStart = GetBarrierCount();
    NoteImageTransferWrite(Src);

    SyncImageForRead(Independent, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    REQUIRE(GetBarrierCount() == BarriersStart);

    SyncImageForRead(Src, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    REQUIRE(GetBarrierCount() == BarriersStart + 1u);

    DestroyImage(Src);
    DestroyImage(Independent);
    FinishCommands();
    REQUIRE(GetValidationErrorCount() == 0u);
}

TEST_CASE("GPU streamout mirror invalidates on non-streamout attrib invalidation, CPU memory overwrite, and overlap",
          "[renderer][vulkan][streamout]") {
    using namespace Renderer::Vulkan;
    using namespace Renderer::Backends::Gx2;
    using namespace Renderer::Backends::Gx2::Internal;

    if (!IsDeviceReady() && !InitDevice(nullptr, true)) SKIP("No Vulkan ICD available");
    InitRenderer();
    FinishCommands();

    std::vector<uint8_t> Mem(0x40000u, 0x11u);
    Buffer Src = CreateBuffer(256u, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, MemoryUse::Upload);
    REQUIRE(Src.Handle != VK_NULL_HANDLE);
    std::memset(Src.Memory.Mapped, 0x5Au, 256u);
    FlushMappedMemory(Src.Memory, 0u, 256u);

    {
        CommandBatchScope Batch;
        VkCommandBuffer Cb = GetCommandBuffer();
        REQUIRE(Cb != VK_NULL_HANDLE);
        CopyStreamoutToGpuMirror(Cb, Mem.data(), 0x10000u, 256u, 0u, 128u, Src.Handle);
    }
    REQUIRE(FinishCommands());

    VkBuffer OutBuf = VK_NULL_HANDLE;
    VkDeviceSize OutOff = 0u;
    REQUIRE(TryResolveGpuStreamoutBuffer(Mem.data(), 0x10000u, 128u, OutBuf, OutOff));

    // GX2_INVALIDATE_ATTRIB_BUFFER (0x01) without STREAM_OUT (0x80) invalidates CPU-updated mirrors.
    Invalidate(0x01u, 0x10000u, 128u);
    REQUIRE_FALSE(TryResolveGpuStreamoutBuffer(Mem.data(), 0x10000u, 128u, OutBuf, OutOff));

    // Re-populate and verify direct guest byte mutation invalidates even without GX2Invalidate.
    {
        CommandBatchScope Batch;
        VkCommandBuffer Cb = GetCommandBuffer();
        REQUIRE(Cb != VK_NULL_HANDLE);
        CopyStreamoutToGpuMirror(Cb, Mem.data(), 0x10000u, 256u, 0u, 128u, Src.Handle);
    }
    REQUIRE(FinishCommands());
    REQUIRE(TryResolveGpuStreamoutBuffer(Mem.data(), 0x10000u, 128u, OutBuf, OutOff));
    Mem[0x10010u] ^= 0xFFu;
    REQUIRE_FALSE(TryResolveGpuStreamoutBuffer(Mem.data(), 0x10000u, 128u, OutBuf, OutOff));

    // Overlapping subrange mirror invalidates the earlier enclosing mirror cleanly.
    {
        CommandBatchScope Batch;
        VkCommandBuffer Cb = GetCommandBuffer();
        REQUIRE(Cb != VK_NULL_HANDLE);
        CopyStreamoutToGpuMirror(Cb, Mem.data(), 0x12000u, 512u, 0u, 128u, Src.Handle);
        CopyStreamoutToGpuMirror(Cb, Mem.data(), 0x12100u, 128u, 0u, 128u, Src.Handle);
    }
    REQUIRE(FinishCommands());
    REQUIRE_FALSE(TryResolveGpuStreamoutBuffer(Mem.data(), 0x12000u, 128u, OutBuf, OutOff));
    REQUIRE(TryResolveGpuStreamoutBuffer(Mem.data(), 0x12100u, 128u, OutBuf, OutOff));
    REQUIRE(OutOff == 0u);

    ShutdownGpuStreamoutMirrors();
    DestroyBuffer(Src);
    REQUIRE(GetValidationErrorCount() == 0u);
}

TEST_CASE("DrainGpuAsync waits for queued async work before returning", "[renderer][vulkan][sync]") {
    using namespace Renderer::Gx2;

    if (!Renderer::Vulkan::IsDeviceReady() && !Renderer::Vulkan::InitDevice(nullptr, true))
        SKIP("No Vulkan ICD available");
    Renderer::Backends::Gx2::InitRenderer();
    StartRenderThread();

    struct FlagWork final : AsyncWork {
        std::atomic<bool>& Done;
        explicit FlagWork(std::atomic<bool>& D) : Done(D) {}
        void Run() override { Done.store(true, std::memory_order_release); }
    };

    std::atomic<bool> Ran{false};
    PostAsyncWork(std::make_unique<FlagWork>(Ran));
    DrainGpuAsync();
    REQUIRE(Ran.load(std::memory_order_acquire));

    StopRenderThread();
    Renderer::Backends::Gx2::FinishRenderer();
    REQUIRE(Renderer::Vulkan::GetValidationErrorCount() == 0u);
}

} // namespace SplatPortEngine::Tests
