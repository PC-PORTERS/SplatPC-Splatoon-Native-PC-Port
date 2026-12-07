#include "Gx2/RenderApi.hpp"
#include "Gx2/Surface.hpp"
#include "ModRenderBridge.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/VkDebugDiag.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkImages.hpp"
#include "Backends/Vulkan/VkSync.hpp"

#include <array>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

static void PopulateDrawInfo(SplatModDrawInfo& Info, uint8_t* Mem, VkCommandBuffer Cb, uint32_t Prim, uint32_t Count,
                             const std::array<VkFormat, 8>& Colors, VkFormat DepthFmt, bool Stencil,
                             const VkRect2D& Area, const std::array<uint32_t, 16>& VsUbAddrs,
                             const std::array<uint32_t, 16>& VsUbSizes, const std::array<uint32_t, 8>& ColorFmts) {
    const auto& S = State();
    Info = {};
    Info.mem = Mem;
    Info.command_buffer = Cb;
    Info.primitive = Prim;
    Info.count = Count;
    Info.color_format = uint32_t(Colors[0]);
    Info.depth_format = uint32_t(DepthFmt);
    Info.has_stencil = Stencil;
    Info.width = Area.extent.width;
    Info.height = Area.extent.height;
    Info.attrib0_addr = S.Attrib[0].GuestAddr;
    Info.attrib0_size = S.Attrib[0].Size;
    Info.attrib0_stride = S.Attrib[0].Stride;
    Info.depth_test = S.Raster.DepthTest;
    Info.blend_enable = S.Raster.Blend;
    Info.target_masks = S.TargetMasks;
    Info.depth_func = uint32_t(S.Raster.DepthFunc);
    Info.depth_range_min = float(S.Raster.DepthRange[0]);
    Info.depth_range_max = float(S.Raster.DepthRange[1]);
    Info.viewport_x = S.Raster.Viewport[0];
    Info.viewport_y = S.Raster.Viewport[1];
    Info.viewport_w = S.Raster.Viewport[2] > 0 ? uint32_t(S.Raster.Viewport[2]) : 0u;
    Info.viewport_h = S.Raster.Viewport[3] > 0 ? uint32_t(S.Raster.Viewport[3]) : 0u;
    Info.is_scan_tv_target = (S.Framebuffer.Colors[0] && S.Framebuffer.Colors[0]->Id == S.ScanTvSourceId);
    Info.has_active_depth = (S.Framebuffer.Depth != nullptr);
    Info.vs_uniform_addrs = VsUbAddrs.data();
    Info.vs_uniform_sizes = VsUbSizes.data();
    Info.color_formats = ColorFmts.data();
}

bool TryModPreDraw(uint8_t* Mem, uint32_t Prim, uint32_t Count, const std::array<VkFormat, 8>& Colors,
                   VkFormat DepthFmt, bool Stencil, bool StreamoutOnly, const std::array<uint32_t, 16>& VsUbAddrs,
                   const std::array<uint32_t, 16>& VsUbSizes, const std::array<uint32_t, 8>& ColorFmts) {
    if (StreamoutOnly || Colors[0] != VK_FORMAT_B10G11R11_UFLOAT_PACK32 || Count < 200u) return false;
    if (!EnsureRendering(StreamoutOnly)) return false;
    const auto& S = State();
    SplatModDrawInfo Info{};
    PopulateDrawInfo(Info, Mem, ::SplatPortEngine::Renderer::Vulkan::GetCommandBuffer(), Prim, Count, Colors, DepthFmt,
                     Stencil, GetRenderArea(), VsUbAddrs, VsUbSizes, ColorFmts);
    if (!ModRenderBridge::NotifyPreDraw(Info)) return false;
    ::SplatPortEngine::Renderer::Vulkan::DebugDiag::NoteModHook(
        "PreSky", S.Framebuffer.Colors[0] ? S.Framebuffer.Colors[0]->Id : 0u,
        S.Framebuffer.Depth ? S.Framebuffer.Depth->Id : 0u, Info.width, Info.height, Count);
    ResetCommandTracking();
    if (S.Framebuffer.Colors[0]) ::SplatPortEngine::Renderer::Vulkan::NoteImageGpuWrite(S.Framebuffer.Colors[0]->Img);
    ::SplatPortEngine::Renderer::Vulkan::NoteGpuWrite();
    ++Counters().Draws;
    return true;
}

void HandleModPostDraw(uint8_t* Mem, VkCommandBuffer Cb, uint32_t Prim, uint32_t Count,
                       const std::array<VkFormat, 8>& Colors, VkFormat DepthFmt, bool Stencil, bool StreamoutOnly,
                       const std::array<uint32_t, 16>& VsUbAddrs, const std::array<uint32_t, 16>& VsUbSizes,
                       const std::array<uint32_t, 8>& ColorFmts) {
    const auto& S = State();
    const VkRect2D Area = GetRenderArea();
    SplatModDrawInfo PostDrawInfo{};
    PopulateDrawInfo(PostDrawInfo, Mem, Cb, Prim, Count, Colors, DepthFmt, Stencil, Area, VsUbAddrs, VsUbSizes,
                     ColorFmts);
    ModRenderBridge::NotifyPostDraw(PostDrawInfo);

    if (StreamoutOnly || S.Framebuffer.Depth || !S.DepthTargetPtr || !S.DepthTargetPtr->Img.Handle ||
        !PostDrawInfo.is_scan_tv_target || Count != 3u || (Prim & 31u) != 4u || S.Raster.DepthTest || S.Raster.Blend ||
        (S.TargetMasks & 15u) != 15u || PostDrawInfo.viewport_x != 0 || PostDrawInfo.viewport_y != 0 ||
        PostDrawInfo.viewport_w != Area.extent.width || PostDrawInfo.viewport_h != Area.extent.height) {
        return;
    }

    ColorTarget* Tv = S.Framebuffer.Colors[0];
    if (!Tv) return;
    EndRendering();
    ::SplatPortEngine::Renderer::Vulkan::BarrierIfDirtyFor(
        VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
        VK_ACCESS_2_SHADER_SAMPLED_READ_BIT | VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT);
    SplatModPostProcessInfo PostInfo{};
    PostInfo.command_buffer = ::SplatPortEngine::Renderer::Vulkan::GetCommandBuffer();
    PostInfo.color_image = Tv->Img.Handle;
    PostInfo.color_view = TextureObjectView(Tv->Tex, 2u, false, false);
    PostInfo.color_format = uint32_t(Tv->Fmt.Attachment);
    PostInfo.depth_image = S.DepthTargetPtr->Img.Handle;
    PostInfo.depth_view = TextureObjectView(S.DepthTargetPtr->Tex, 2u, false, false);
    PostInfo.depth_format = uint32_t(S.DepthTargetPtr->Format);
    PostInfo.width = Tv->Width;
    PostInfo.height = Tv->Height;
    PostInfo.mem = Mem;
    PostInfo.vs_uniform_addrs = VsUbAddrs.data();
    PostInfo.vs_uniform_sizes = VsUbSizes.data();
    PostInfo.depth_range_min = PostDrawInfo.depth_range_min;
    PostInfo.depth_range_max = PostDrawInfo.depth_range_max;
    PostInfo.depth_func = PostDrawInfo.depth_func;
    ModRenderBridge::NotifyPostProcess(PostInfo);
    ::SplatPortEngine::Renderer::Vulkan::DebugDiag::NoteModHook("PostProc", Tv->Id, S.DepthTargetPtr->Id, Tv->Width,
                                                                Tv->Height, Count);
    ::SplatPortEngine::Renderer::Vulkan::NoteImageGpuWrite(Tv->Img);
    ::SplatPortEngine::Renderer::Vulkan::NoteGpuWrite(VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                                                      VK_ACCESS_2_TRANSFER_WRITE_BIT);
    ResetCommandTracking();
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
