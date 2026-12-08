#include "Cafe/Gx2/Gx2DisplayListDetail.hpp"
#include "Core/MemoryAccess.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/Gx2/VkStageDescriptorCache.hpp"
#include "Backends/Vulkan/PresentFx.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkHazardTracker.hpp"
#include "Backends/Vulkan/VkImages.hpp"
#include "Backends/Vulkan/VkMemory.hpp"
#include "Backends/Vulkan/VkSync.hpp"
#include "Gx2/RenderApi.hpp"
#include "Gx2/Surface.hpp"
#include "Ui/DisplaySettings.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <memory>
#include <vector>

namespace SplatPortEngine::Tests {

namespace TestDetail {

void DummyListCommand(::CPUState*) {}
void DummyDescriptorCommand(::CPUState*, const uint8_t*) {}

} // namespace TestDetail

TEST_CASE("Vulkan depth formats keep FloatD24S8 on D24_UNORM_S8_UINT by default", "[renderer][vulkan][gx2]") {
    using namespace Renderer::Backends::Gx2;
    using namespace Renderer::Backends::Gx2::Internal;

    const VkFormatInfo Fmt0811 = GetVkFormat(SurfaceFormat::FloatD24S8);
    REQUIRE(Fmt0811.Depth);
    REQUIRE(Fmt0811.Format == VK_FORMAT_D24_UNORM_S8_UINT);
    REQUIRE(Fmt0811.Attachment == VK_FORMAT_D24_UNORM_S8_UINT);
    REQUIRE(Fmt0811.Bpp == 4u);

    const VkFormatInfo Fmt081C = GetVkFormat(0x081Cu);
    REQUIRE(Fmt081C.Depth);
    REQUIRE(Fmt081C.Format == VK_FORMAT_D32_SFLOAT_S8_UINT);
    REQUIRE(Fmt081C.Attachment == VK_FORMAT_D32_SFLOAT_S8_UINT);
}

TEST_CASE("Native context snapshot preserves CurVsAttribs alongside shader bindings", "[renderer][vulkan][gx2]") {
    using namespace Renderer::Backends::Gx2;
    using namespace Renderer::Backends::Gx2::Internal;

    auto& S = State();
    S = RenderState{};
    S.CurVs = 0x10001000u;
    S.CurPs = 0x10002000u;
    S.ActiveFetch = 0x10003000u;
    S.CurVsAttribs = 0x0000003Fu;

    SaveContextState(0x20000000u);

    S.CurVs = 0x99990000u;
    S.CurPs = 0x99990001u;
    S.ActiveFetch = 0x99990002u;
    S.CurVsAttribs = 0x00000001u;

    RestoreContextState(0x20000000u, nullptr);
    REQUIRE(S.CurVs == 0x10001000u);
    REQUIRE(S.CurPs == 0x10002000u);
    REQUIRE(S.ActiveFetch == 0x10003000u);
    REQUIRE(S.CurVsAttribs == 0x0000003Fu);

    S = RenderState{};
}

TEST_CASE("Blanket texture invalidation skips full cache walk safely", "[renderer][vulkan][gx2]") {
    using namespace Renderer::Backends::Gx2;

    Internal::State() = RenderState{};
    InvalidateTextures(0u, 0xFFFFFFFFu);
    InvalidateTextures(0x1000u, 0xFFFFFFFFu);
    REQUIRE(Internal::State().TexMap.empty());
}

TEST_CASE("Display list archive preserves commands across staging buffer reuse", "[runtime][gx2][dl]") {
    using namespace Runtime::Cafe::Gx2Detail;

    std::vector<RecordedCommand> Src(2);
    Src[0].Fn = TestDetail::DummyListCommand;
    Src[0].R = {1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u};
    Src[0].F = {1.5, -2.25, 0.0, 4.0, 0.0, 0.0, 0.0, 0.0};
    Src[0].Words = {0xDEAD0001u, 0xBEEF0002u};

    Src[1].DescFn = TestDetail::DummyDescriptorCommand;
    Src[1].R[0] = 0xCAFE0000u;
    Src[1].Descriptor = {0x11u, 0x22u, 0x33u, 0x44u, 0x55u};

    const uint64_t Offset = ArchiveCommands(Src);
    REQUIRE(Offset != NotArchivedOffset());

    const SharedCommands Restored = RestoreArchivedCommands(Offset);
    REQUIRE(Restored != nullptr);
    REQUIRE(Restored->size() == 2u);
    REQUIRE((*Restored)[0].Fn == TestDetail::DummyListCommand);
    REQUIRE((*Restored)[0].R == Src[0].R);
    REQUIRE((*Restored)[0].F == Src[0].F);
    REQUIRE((*Restored)[0].Words == Src[0].Words);
    REQUIRE((*Restored)[1].DescFn == TestDetail::DummyDescriptorCommand);
    REQUIRE((*Restored)[1].R[0] == 0xCAFE0000u);
    REQUIRE((*Restored)[1].Descriptor == Src[1].Descriptor);
}

TEST_CASE("Baked archive deduplicates identical Static payloads and round-trips packed ops", "[runtime][gx2][dl]") {
    using namespace Runtime::Cafe::Gx2Detail;

    ResetDisplayListStoreForTest();
    SetArchiveGenerationLimitForTest(1024u);

    BakedList A;
    A.Ops.push_back(BakedOp{BakedOpKind::UniformWords, 1u, 4u, 3u, 0u, 0u, 0u, 0u, 0u, 0u});
    for (uint32_t I = 0u; I < 64u; ++I) {
        A.Ops.push_back(BakedOp{BakedOpKind::DrawIndexedEx2, 0u, 0u, 4u, 36u, 1u, 0x1234u, 2u, 0x5678u, 7u});
    }
    A.WordPool = {11u, 22u, 33u, 44u};
    A.DescPool = {0xAAu, 0xBBu, 0xCCu};

    const uint64_t First = ArchiveBaked(A, false, false);
    REQUIRE(First != NotArchivedOffset());
    for (int I = 0; I < 64; ++I) {
        REQUIRE(ArchiveBaked(A, false, false) == First);
    }

    BakedList B;
    B.Ops = A.Ops;
    B.WordPool = A.WordPool;
    B.DescPool = A.DescPool;
    B.Ops[1].Arg6 = 8u;
    const uint64_t Second = ArchiveBaked(B, false, false);
    REQUIRE(Second != NotArchivedOffset());
    REQUIRE(Second != First);

    const SharedBaked RestoredA = RestoreArchivedBaked(First);
    const SharedBaked RestoredB = RestoreArchivedBaked(Second);
    REQUIRE(RestoredA != nullptr);
    REQUIRE(RestoredB != nullptr);
    REQUIRE(RestoredA->Ops.size() == 65u);
    REQUIRE(RestoredA->Ops[0].Kind == BakedOpKind::UniformWords);
    REQUIRE(RestoredA->Ops[0].IsPixel == 1u);
    REQUIRE(RestoredA->Ops[0].WordCount == 4u);
    REQUIRE(RestoredA->Ops[1].Arg6 == 7u);
    REQUIRE(RestoredA->WordPool == A.WordPool);
    REQUIRE(RestoredA->DescPool == A.DescPool);
    REQUIRE(RestoredB->Ops[1].Arg6 == 8u);

    ResetDisplayListStoreForTest();
}

TEST_CASE("Display list archive restores copied tagged list after LRU eviction", "[runtime][gx2][dl]") {
    using namespace Runtime::Cafe::Gx2Detail;

    std::vector<uint8_t> Mem(0x20000u, 0u);
    constexpr uint32_t StagingBuf = 0x1000u;
    constexpr uint32_t CopyBuf = 0x4000u;

    auto Cmds = std::make_shared<std::vector<RecordedCommand>>(1);
    (*Cmds)[0].Fn = TestDetail::DummyListCommand;
    (*Cmds)[0].R[0] = 0x42424242u;

    const uint32_t Id = PublishRecording(Mem.data(), StagingBuf, true, false, 0u, 0x123456789ABCDEF0ull, Cmds, {});
    Runtime::Write32(Mem.data(), StagingBuf, DlTagNop);
    Runtime::Write32(Mem.data(), StagingBuf + 4u, DlTagMagic);
    Runtime::Write32(Mem.data(), StagingBuf + 8u, Id);

    // Copy tagged header to another guest buffer and overwrite the staging buffer.
    Runtime::Write32(Mem.data(), CopyBuf, DlTagNop);
    Runtime::Write32(Mem.data(), CopyBuf + 4u, DlTagMagic);
    Runtime::Write32(Mem.data(), CopyBuf + 8u, Id);
    Runtime::Write32(Mem.data(), StagingBuf + 8u, Id + 1u);

    SharedCommands FoundCmds;
    SharedBaked FoundBaked;
    REQUIRE(FindRecordedList(Mem.data(), CopyBuf, 32u, FoundCmds, FoundBaked));
    REQUIRE(FoundCmds != nullptr);
    REQUIRE(FoundCmds->size() == 1u);
    REQUIRE((*FoundCmds)[0].R[0] == 0x42424242u);
}

TEST_CASE("Non-push StageDescriptors safely bind dynamic UBO and image sets under validation",
          "[renderer][vulkan][descriptors]") {
    using namespace Renderer::Backends::Gx2;
    using namespace Renderer::Backends::Gx2::Internal;
    namespace Vk = Renderer::Vulkan;

    if (!Vk::IsDeviceReady() && !Vk::InitDevice(nullptr, true)) SKIP("No Vulkan ICD available");
    InitRenderer();
    ShutdownDescriptorPools();

    const VkDevice Dev = Vk::GetDevice();
    const VkDescriptorSetLayoutBinding Bindings[2] = {
        {0u, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1u, VK_SHADER_STAGE_VERTEX_BIT, nullptr},
        {1u, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1u, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
    };
    const VkDescriptorSetLayoutCreateInfo DsCi{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0u, 2u,
                                               Bindings};
    VkDescriptorSetLayout DsLayout = VK_NULL_HANDLE;
    REQUIRE(vkCreateDescriptorSetLayout(Dev, &DsCi, nullptr, &DsLayout) == VK_SUCCESS);
    const VkPipelineLayoutCreateInfo PipeCi{
        VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0u, 1u, &DsLayout, 0u, nullptr};
    VkPipelineLayout PipeLayout = VK_NULL_HANDLE;
    REQUIRE(vkCreatePipelineLayout(Dev, &PipeCi, nullptr, &PipeLayout) == VK_SUCCESS);

    Program Prog{};
    Prog.SetLayout = DsLayout;
    Prog.Layout = PipeLayout;
    Prog.Push = false;
    Prog.DynamicOffsetIndex.fill(-1);
    Prog.DynamicUniformBindings.push_back(0u);
    Prog.DynamicOffsetIndex[0] = 0;

    TexObject* Tex = DummyTexture(2u, false, false, false);
    REQUIRE(Tex != nullptr);
    const VkImageView View = TextureObjectView(*Tex, 2u, false, false);
    const VkSampler Sampler = TextureObjectSampler(Tex->Params, false, false);
    const Vk::UploadSpan Ubo = Vk::AllocateUpload(256u, 256u);
    REQUIRE(Ubo.BufferHandle != VK_NULL_HANDLE);

    {
        Vk::CommandBatchScope Batch;
        const VkCommandBuffer Cb = Vk::GetCommandBuffer();
        StageDescriptors D{};
        AppendStageBufferWrite(D, Ubo.BufferHandle, 0u, 128u, 0u);
        AppendStageImageWrite(D, Sampler, View, 1u);
        D.StageBuildId = {11u, 22u};
        REQUIRE(BindStageDescriptors(Cb, Prog, D));

        D = {};
        AppendStageBufferWrite(D, Ubo.BufferHandle, 256u, 128u, 0u);
        AppendStageImageWrite(D, Sampler, View, 1u);
        D.StageBuildId = {33u, 22u};
        REQUIRE(BindStageDescriptors(Cb, Prog, D));
    }
    REQUIRE(Vk::FinishCommands());
    REQUIRE(Vk::GetValidationErrorCount() == 0u);
    ShutdownDescriptorPools();
    vkDestroyPipelineLayout(Dev, PipeLayout, nullptr);
    vkDestroyDescriptorSetLayout(Dev, DsLayout, nullptr);
}

TEST_CASE("Vulkan 8K display limit checks and PresentFx compute passes run without validation errors",
          "[renderer][vulkan][present_fx]") {
    using namespace Renderer::Backends::Gx2;
    using namespace Renderer::Backends::Gx2::Internal;
    namespace Vk = Renderer::Vulkan;
    namespace Ui = Renderer::Ui;

    if (!Vk::IsDeviceReady() && !Vk::InitDevice(nullptr, true)) SKIP("No Vulkan ICD available");
    InitRenderer();

    const auto& Lim = Vk::GetCaps().Limits;
    const bool Ok8k = SetDisplayResolution(7680u, 4320u);
    const bool Supported8k = 7680u <= Lim.maxImageDimension2D && 4320u <= Lim.maxImageDimension2D &&
                             7680u <= Lim.maxFramebufferWidth && 4320u <= Lim.maxFramebufferHeight;
    REQUIRE(Ok8k == Supported8k);
    REQUIRE_FALSE(SetDisplayResolution(Lim.maxImageDimension2D + 1u, 720u));

    constexpr uint32_t kW = 128u, kH = 72u;
    Vk::Image Src{};
    Vk::ImageDesc Desc{};
    Desc.Format = VK_FORMAT_R8G8B8A8_UNORM;
    Desc.Width = kW;
    Desc.Height = kH;
    Desc.Usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    REQUIRE(Vk::CreateImage(Src, Desc));

    const Vk::UploadSpan Span = Vk::AllocateUpload(size_t(kW) * kH * 4u, 16u);
    REQUIRE(Span.Data != nullptr);
    for (uint32_t Y = 0u; Y < kH; ++Y) {
        for (uint32_t X = 0u; X < kW; ++X) {
            const bool Hi = (int(X) - int(Y) * 2) > 0;
            uint8_t* P = Span.Data + (size_t(Y) * kW + X) * 4u;
            P[0] = Hi ? 240u : 20u;
            P[1] = Hi ? 240u : 20u;
            P[2] = Hi ? 240u : 20u;
            P[3] = 255u;
        }
    }
    VkBufferImageCopy Region{};
    Region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0u, 0u, 1u};
    Region.imageExtent = {kW, kH, 1u};
    Vk::SyncImageForWrite(Src, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, true);
    vkCmdCopyBufferToImage(Vk::GetCommandBuffer(), Span.BufferHandle, Src.Handle, VK_IMAGE_LAYOUT_GENERAL, 1u, &Region);
    Vk::NoteImageWriteStage(Src, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);

    const int OffAa = static_cast<int>(Ui::AntiAliasingMode::Off);
    const int FxaaAa = static_cast<int>(Ui::AntiAliasingMode::Fxaa);
    const int SmaaAa = static_cast<int>(Ui::AntiAliasingMode::Smaa);
    const int OffUp = static_cast<int>(Ui::UpscalerMode::Off);
    const int FsrUp = static_cast<int>(Ui::UpscalerMode::Fsr);
    const int AnimeUp = static_cast<int>(Ui::UpscalerMode::Anime4K);

    // 1. Off + Off fast path.
    const auto Off = Vk::PresentFx::ApplyExplicit(Src, kW, kH, 256u, 144u, OffAa, OffUp, 70);
    REQUIRE(Off.Img == nullptr);

    // 2. FXAA + Off (same resolution).
    const auto Fxaa = Vk::PresentFx::ApplyExplicit(Src, kW, kH, kW, kH, FxaaAa, OffUp, 70);
    REQUIRE(Fxaa.Img != nullptr);
    REQUIRE(Fxaa.Width == kW);
    REQUIRE(Fxaa.Height == kH);
    std::vector<uint8_t> Pixels;
    REQUIRE(
        Vk::ReadImageSubresource(*const_cast<Vk::Image*>(Fxaa.Img), VK_IMAGE_ASPECT_COLOR_BIT, 0u, 0u, kW, kH, Pixels));
    REQUIRE(Pixels[(2u * kW + 100u) * 4u] >= 230u);
    REQUIRE(Pixels[(50u * kW + 4u) * 4u] <= 30u);

    // 3. SMAA + Off (same resolution, 3-pass).
    const auto Smaa = Vk::PresentFx::ApplyExplicit(Src, kW, kH, kW, kH, SmaaAa, OffUp, 70);
    REQUIRE(Smaa.Img != nullptr);
    REQUIRE(Smaa.Width == kW);
    REQUIRE(Smaa.Height == kH);
    REQUIRE(
        Vk::ReadImageSubresource(*const_cast<Vk::Image*>(Smaa.Img), VK_IMAGE_ASPECT_COLOR_BIT, 0u, 0u, kW, kH, Pixels));
    REQUIRE(Pixels[(2u * kW + 100u) * 4u] >= 230u);
    REQUIRE(Pixels[(50u * kW + 4u) * 4u] <= 30u);

    // 4. FSR 1.0 (EASU + RCAS 2x upscale, and RCAS-only 1x).
    const auto Fsr2x = Vk::PresentFx::ApplyExplicit(Src, kW, kH, kW * 2u, kH * 2u, OffAa, FsrUp, 80);
    REQUIRE(Fsr2x.Img != nullptr);
    REQUIRE(Fsr2x.Width == kW * 2u);
    REQUIRE(Fsr2x.Height == kH * 2u);
    REQUIRE(Vk::ReadImageSubresource(*const_cast<Vk::Image*>(Fsr2x.Img), VK_IMAGE_ASPECT_COLOR_BIT, 0u, 0u, kW * 2u,
                                     kH * 2u, Pixels));
    REQUIRE(Pixels[(4u * (kW * 2u) + 200u) * 4u] >= 230u);
    REQUIRE(Pixels[(100u * (kW * 2u) + 8u) * 4u] <= 30u);

    const auto Fsr1x = Vk::PresentFx::ApplyExplicit(Src, kW, kH, kW, kH, OffAa, FsrUp, 80);
    REQUIRE(Fsr1x.Img != nullptr);
    REQUIRE(Fsr1x.Width == kW);
    REQUIRE(Fsr1x.Height == kH);

    // 5. SMAA + Anime4K 2x upscale.
    const auto A4k = Vk::PresentFx::ApplyExplicit(Src, kW, kH, kW * 2u, kH * 2u, SmaaAa, AnimeUp, 75);
    REQUIRE(A4k.Img != nullptr);
    REQUIRE(A4k.Width == kW * 2u);
    REQUIRE(A4k.Height == kH * 2u);
    REQUIRE(Vk::ReadImageSubresource(*const_cast<Vk::Image*>(A4k.Img), VK_IMAGE_ASPECT_COLOR_BIT, 0u, 0u, kW * 2u,
                                     kH * 2u, Pixels));
    REQUIRE(Pixels[(4u * (kW * 2u) + 200u) * 4u] >= 230u);
    REQUIRE(Pixels[(100u * (kW * 2u) + 8u) * 4u] <= 30u);

    REQUIRE(Vk::GetValidationErrorCount() == 0u);
    Vk::PresentFx::Shutdown();
    Vk::DestroyImage(Src);
}

} // namespace SplatPortEngine::Tests
