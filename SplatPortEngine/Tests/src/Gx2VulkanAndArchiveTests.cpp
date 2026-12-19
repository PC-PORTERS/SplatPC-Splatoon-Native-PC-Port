#include "Cafe/Gx2/Gx2DisplayListDetail.hpp"
#include "Core/MemoryAccess.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/Gx2/VkStageDescriptorCache.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkHazardTracker.hpp"
#include "Backends/Vulkan/VkImages.hpp"
#include "Backends/Vulkan/VkMemory.hpp"
#include "Backends/Vulkan/VkSync.hpp"
#include "Gx2/RenderApi.hpp"
#include "Gx2/Surface.hpp"
#include "ModRenderBridge.hpp"

#include <SDL3/SDL_loadso.h>
#include <catch2/catch_test_macros.hpp>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace SplatPortEngine::Tests {

namespace TestDetail {

void DummyListCommand(::CPUState*) {}
void DummyDescriptorCommand(::CPUState*, const uint8_t*) {}

void HostLog(SplatModLogLevel, const char* Tag, const char* Fmt, ...) {
    va_list Args;
    va_start(Args, Fmt);
    std::fprintf(stderr, "[%s] ", Tag ? Tag : "mod");
    std::vfprintf(stderr, Fmt, Args);
    std::fprintf(stderr, "\n");
    va_end(Args);
}

#ifdef SPLATPORT_PRESENT_FX_MOD_PATH
struct ScopedEnvReset {
    struct Entry {
        const char* Name;
        std::optional<std::string> Saved;
    };
    std::vector<Entry> Entries;
    explicit ScopedEnvReset(std::initializer_list<const char*> Names) {
        for (const char* Name : Names) {
            const char* Val = std::getenv(Name);
            Entries.push_back({Name, Val ? std::optional<std::string>(Val) : std::nullopt});
#ifdef _WIN32
            _putenv_s(Name, "");
#else
            unsetenv(Name);
#endif
        }
    }
    ~ScopedEnvReset() {
        for (const auto& E : Entries) {
#ifdef _WIN32
            _putenv_s(E.Name, E.Saved ? E.Saved->c_str() : "");
#else
            if (E.Saved)
                setenv(E.Name, E.Saved->c_str(), 1);
            else
                unsetenv(E.Name);
#endif
        }
    }
};

VkImageView CreatePresentFxTestSource(Renderer::Vulkan::Image& Src, uint32_t W, uint32_t H) {
    namespace Vk = Renderer::Vulkan;
    Vk::ImageDesc Desc{};
    Desc.Format = VK_FORMAT_R8G8B8A8_UNORM;
    Desc.Width = W;
    Desc.Height = H;
    Desc.Usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    REQUIRE(Vk::CreateImage(Src, Desc));

    const Vk::UploadSpan Span = Vk::AllocateUpload(size_t(W) * H * 4u, 16u);
    REQUIRE(Span.Data != nullptr);
    for (uint32_t Y = 0u; Y < H; ++Y) {
        for (uint32_t X = 0u; X < W; ++X) {
            uint8_t Val = ((int(X) - int(Y) * 2) > 0) ? 240u : 20u;
            if (X >= 96u && X < 112u && Y >= 40u && Y < 64u) {
                if (X < 103u)
                    Val = 70u;
                else if (X == 103u)
                    Val = 80u;
                else
                    Val = 90u;
            }
            uint8_t* P = Span.Data + (size_t(Y) * W + X) * 4u;
            P[0] = Val;
            P[1] = Val;
            P[2] = Val;
            P[3] = 255u;
        }
    }
    VkBufferImageCopy Region{};
    Region.bufferOffset = Span.Offset;
    Region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0u, 0u, 1u};
    Region.imageExtent = {W, H, 1u};
    Vk::SyncImageForWrite(Src, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, true);
    vkCmdCopyBufferToImage(Vk::GetCommandBuffer(), Span.BufferHandle, Src.Handle, VK_IMAGE_LAYOUT_GENERAL, 1u, &Region);
    Vk::NoteImageWriteStage(Src, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);

    Vk::ImageViewDesc ViewDesc{};
    ViewDesc.Type = VK_IMAGE_VIEW_TYPE_2D;
    ViewDesc.Format = VK_FORMAT_R8G8B8A8_UNORM;
    ViewDesc.Aspect = VK_IMAGE_ASPECT_COLOR_BIT;
    const VkImageView SrcView = Vk::GetImageView(Src, ViewDesc);
    REQUIRE(SrcView != VK_NULL_HANDLE);
    return SrcView;
}

uint32_t CountIntermediateEdgePixels(const std::vector<uint8_t>& Pixels, uint32_t DstW, uint32_t Scale) {
    uint32_t Count = 0u;
    const int Band = static_cast<int>(2u * Scale + 1u);
    for (uint32_t Y = 4u * Scale; Y < 32u * Scale; ++Y) {
        const int CenterX = static_cast<int>(2u * Y);
        const int MinX = std::max(0, CenterX - Band);
        const int MaxX = std::min(static_cast<int>(DstW) - 1, CenterX + Band);
        for (int X = MinX; X <= MaxX; ++X) {
            const uint8_t R = Pixels[(size_t(Y) * DstW + static_cast<uint32_t>(X)) * 4u];
            if (R > 30u && R < 230u) ++Count;
        }
    }
    return Count;
}

std::vector<uint8_t> RunPresentFxCase(const std::filesystem::path& TempDir, const SplatModHost& Host,
                                      SplatModInitFn InitFn, SplatModShutdownFn ShutdownFn,
                                      Renderer::Vulkan::Image& Src, VkImageView SrcView, uint32_t SrcW, uint32_t SrcH,
                                      const char* AaMode, const char* Upscaler, int Sharpness, uint32_t DstW,
                                      uint32_t DstH, bool ExpectModified) {
    namespace Vk = Renderer::Vulkan;
    {
        std::ofstream Ini(TempDir / "present_fx.ini", std::ios::trunc);
        Ini << "aa_mode=" << AaMode << "\nupscaler=" << Upscaler << "\nupscaler_sharpness=" << Sharpness << "\n";
    }
    REQUIRE(InitFn(&Host));
    Vk::SyncImageForRead(Src, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    SplatModPresentInfo Info{};
    Info.command_buffer = Vk::GetCommandBuffer();
    Info.src_image = Src.Handle;
    Info.src_view = SrcView;
    Info.src_format = static_cast<uint32_t>(VK_FORMAT_R8G8B8A8_UNORM);
    Info.src_width = SrcW;
    Info.src_height = SrcH;
    Info.dst_width = DstW;
    Info.dst_height = DstH;
    Info.src_tex_width = SrcW;
    Info.src_tex_height = SrcH;

    SplatModPresentOutput Out{};
    const bool Modified = Renderer::ModRenderBridge::NotifyPresent(Info, Out);
    REQUIRE(Modified == ExpectModified);
    std::vector<uint8_t> Pixels;
    if (ExpectModified) {
        REQUIRE(Out.image != nullptr);
        REQUIRE(Out.view != nullptr);
        REQUIRE(Out.width == DstW);
        REQUIRE(Out.height == DstH);
        Vk::Image OutWrap{};
        OutWrap.Handle = reinterpret_cast<VkImage>(Out.image);
        OutWrap.Desc.Format = VK_FORMAT_R8G8B8A8_UNORM;
        OutWrap.Desc.Width = Out.width;
        OutWrap.Desc.Height = Out.height;
        REQUIRE(Vk::ReadImageSubresource(OutWrap, VK_IMAGE_ASPECT_COLOR_BIT, 0u, 0u, DstW, DstH, Pixels));
        const uint32_t Scale = DstW / SrcW;
        REQUIRE(Pixels[(2u * Scale * DstW + 100u * Scale) * 4u] >= 230u);
        REQUIRE(Pixels[(50u * Scale * DstW + 4u * Scale) * 4u] <= 30u);
    }
    REQUIRE(Vk::FinishCommands());
    ShutdownFn();
    return Pixels;
}
#endif

} // namespace TestDetail

TEST_CASE("Vulkan depth formats keep FloatD24S8 on D24_UNORM_S8_UINT by default", "[renderer][vulkan][gx2]") {
    using namespace Renderer::Backends::Gx2;
    using namespace Renderer::Backends::Gx2::Internal;

    const VkFormatInfo Fmt0811 = GetVkFormat(Renderer::Gx2::SurfaceFormat::FloatD24S8);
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

#ifdef SPLATPORT_PRESENT_FX_MOD_PATH
TEST_CASE("PresentFxMod executes FXAA, SMAA, FSR 1.0, and Anime4K via ModRenderBridge",
          "[renderer][vulkan][present_fx][mods]") {
    using namespace Renderer::Backends::Gx2;
    namespace Vk = Renderer::Vulkan;
    namespace fs = std::filesystem;

    if (!Vk::IsDeviceReady() && !Vk::InitDevice(nullptr, true)) SKIP("No Vulkan ICD available");
    InitRenderer();
    const fs::path ModPath(SPLATPORT_PRESENT_FX_MOD_PATH);
    REQUIRE(fs::exists(ModPath));
    const fs::path TempDir = fs::temp_directory_path() / "splatport_present_fx_mod_test";
    std::error_code Ec;
    fs::remove_all(TempDir, Ec);
    fs::create_directories(TempDir, Ec);
    fs::copy(ModPath.parent_path() / "PresentFxShaders", TempDir / "PresentFxShaders",
             fs::copy_options::recursive | fs::copy_options::overwrite_existing, Ec);
    REQUIRE_FALSE(Ec);

    static std::string ModsDirStr;
    ModsDirStr = TempDir.string();

    SplatModHost Host{};
    Host.abi_version = SPLATMOD_ABI_VERSION;
    Host.struct_size = sizeof(SplatModHost);
    Host.game_revision = 288u;
    Host.mods_dir = []() -> const char* { return ModsDirStr.c_str(); };
    Host.log = &TestDetail::HostLog;
    Host.set_render_hook = [](const SplatModRenderCallbacks* Cb, void* User) -> SplatModHookHandle {
        return Cb ? Renderer::ModRenderBridge::RegisterCallbacks(*Cb, User) : 0u;
    };
    Host.unhook_extension = [](SplatModHookHandle Handle) -> bool {
        return Renderer::ModRenderBridge::UnregisterCallbacks(Handle);
    };

    SDL_SharedObject* Lib = SDL_LoadObject(ModPath.string().c_str());
    REQUIRE(Lib != nullptr);
    auto InfoFn = reinterpret_cast<SplatModInfoFn>(SDL_LoadFunction(Lib, "splatmod_info"));
    auto InitFn = reinterpret_cast<SplatModInitFn>(SDL_LoadFunction(Lib, "splatmod_init"));
    auto ShutdownFn = reinterpret_cast<SplatModShutdownFn>(SDL_LoadFunction(Lib, "splatmod_shutdown"));
    REQUIRE(InfoFn != nullptr);
    REQUIRE(InitFn != nullptr);
    REQUIRE(ShutdownFn != nullptr);
    REQUIRE(InfoFn()->abi_version == SPLATMOD_ABI_VERSION);

    constexpr uint32_t kW = 128u, kH = 72u;
    Vk::Image Src{};
    const VkImageView SrcView = TestDetail::CreatePresentFxTestSource(Src, kW, kH);

    TestDetail::ScopedEnvReset EnvGuard({"SPLATPORT_AA_MODE", "RBREW_AA_MODE", "SPLATPORT_ANTIALIASING",
                                         "RBREW_ANTIALIASING", "SPLATPORT_UPSCALER", "RBREW_UPSCALER",
                                         "SPLATPORT_UPSCALER_SHARPNESS", "RBREW_UPSCALER_SHARPNESS",
                                         "SPLATPORT_PRESENT_FX_SHADERS_DIR"});

    auto Run = [&](const char* AaMode, const char* Upscaler, int Sharpness, uint32_t DstW, uint32_t DstH,
                   bool ExpectModified) {
        return TestDetail::RunPresentFxCase(TempDir, Host, InitFn, ShutdownFn, Src, SrcView, kW, kH, AaMode, Upscaler,
                                            Sharpness, DstW, DstH, ExpectModified);
    };

    REQUIRE(Run("off", "off", 70, 256u, 144u, false).empty());

    const auto FxaaPixels = Run("fxaa", "off", 70, kW, kH, true);
    REQUIRE(TestDetail::CountIntermediateEdgePixels(FxaaPixels, kW, 1u) > 0u);

    const auto SmaaPixels = Run("smaa", "off", 70, kW, kH, true);
    REQUIRE(TestDetail::CountIntermediateEdgePixels(SmaaPixels, kW, 1u) > 0u);

    const auto Fsr2xPixels = Run("off", "fsr", 80, kW * 2u, kH * 2u, true);
    REQUIRE(TestDetail::CountIntermediateEdgePixels(Fsr2xPixels, kW * 2u, 2u) > 0u);

    const auto Fsr80 = Run("off", "fsr", 80, kW, kH, true);
    const auto Fsr100 = Run("off", "fsr", 100, kW, kH, true);
    REQUIRE(Fsr80 != Fsr100);
    const uint8_t Fsr80Left = Fsr80[(52u * kW + 102u) * 4u];
    const uint8_t Fsr100Left = Fsr100[(52u * kW + 102u) * 4u];
    const uint8_t Fsr80Right = Fsr80[(52u * kW + 104u) * 4u];
    const uint8_t Fsr100Right = Fsr100[(52u * kW + 104u) * 4u];
    REQUIRE((Fsr80Left != Fsr100Left || Fsr80Right != Fsr100Right));

    const auto Anime4kPixels = Run("smaa", "anime4k", 75, kW * 2u, kH * 2u, true);
    REQUIRE(TestDetail::CountIntermediateEdgePixels(Anime4kPixels, kW * 2u, 2u) > 0u);

    REQUIRE(Vk::GetValidationErrorCount() == 0u);
    Vk::DestroyImage(Src);
    SDL_UnloadObject(Lib);
    fs::remove_all(TempDir, Ec);
}
#endif

TEST_CASE("Vulkan 8K display resolution limit checks", "[renderer][vulkan][resolution]") {
    using namespace Renderer::Backends::Gx2;
    using namespace Renderer::Backends::Gx2::Internal;
    namespace Vk = Renderer::Vulkan;

    if (!Vk::IsDeviceReady() && !Vk::InitDevice(nullptr, true)) SKIP("No Vulkan ICD available");
    InitRenderer();

    const auto& Lim = Vk::GetCaps().Limits;
    const bool Ok8k = SetDisplayResolution(7680u, 4320u);
    const bool Supported8k = 7680u <= Lim.maxImageDimension2D && 4320u <= Lim.maxImageDimension2D &&
                             7680u <= Lim.maxFramebufferWidth && 4320u <= Lim.maxFramebufferHeight;
    REQUIRE(Ok8k == Supported8k);
    REQUIRE_FALSE(SetDisplayResolution(Lim.maxImageDimension2D + 1u, 720u));
}

} // namespace SplatPortEngine::Tests
