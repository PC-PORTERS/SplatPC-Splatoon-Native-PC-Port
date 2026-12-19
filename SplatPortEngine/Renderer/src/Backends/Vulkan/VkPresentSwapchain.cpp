#include "Backends/Vulkan/VkInternal.hpp"
#include "ModRenderBridge.hpp"
#include "Backends/Vulkan/VkHazardTracker.hpp"
#include "Backends/Vulkan/VkSwapchain.hpp"
#include "Backends/Vulkan/Overlay.hpp"
#include "Ui/DisplaySettings.hpp"
#include "Ui/ImGuiOverlay.hpp"

#include <SDL3/SDL_vulkan.h>

#include <algorithm>

namespace SplatPortEngine::Renderer::Vulkan {

namespace Detail {

static VkImageView SwapchainImageView(uint32_t Index) {
    auto& S = GetSwapState();
    if (S.Views.size() != S.Images.size()) S.Views.resize(S.Images.size(), VK_NULL_HANDLE);
    if (S.Views[Index] == VK_NULL_HANDLE) {
        VkImageViewCreateInfo Info{};
        Info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        Info.image = S.Images[Index];
        Info.viewType = VK_IMAGE_VIEW_TYPE_2D;
        Info.format = S.Format;
        Info.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0u, 1u, 0u, 1u};
        if (vkCreateImageView(GetDevice(), &Info, nullptr, &S.Views[Index]) != VK_SUCCESS) {
            S.Views[Index] = VK_NULL_HANDLE;
        }
    }
    return S.Views[Index];
}

struct ModPresentResult {
    SplatModPresentOutput Out{};
    bool Has{false};
};

static void WaitQueueIdle() {
    std::lock_guard QueueLock(GetDeviceState().QueueMutex);
    vkQueueWaitIdle(GetQueue());
}

static bool EnsureSwapchainMatchesWindow(SwapchainState& S) {
    int W = 0;
    int H = 0;
    SDL_GetWindowSizeInPixels(GetWindow(), &W, &H);
    if (W <= 0 || H <= 0) return false;
    const bool WantGsync = Ui::GetDisplayConfig().Gsync.load(std::memory_order_relaxed);
    const bool Stale = S.Handle == VK_NULL_HANDLE || uint32_t(W) != S.Extent.width || uint32_t(H) != S.Extent.height ||
                       S.Gsync != WantGsync;
    if (!Stale) return true;
    WaitQueueIdle();
    return CreateOrRecreateSwapchain();
}

static bool AcquireSwapchainImage(SwapchainState& S, VkSemaphore Acquired, uint32_t& Index) {
    VkResult Res = vkAcquireNextImageKHR(GetDevice(), S.Handle, UINT64_MAX, Acquired, VK_NULL_HANDLE, &Index);
    if (Res == VK_ERROR_OUT_OF_DATE_KHR) {
        WaitQueueIdle();
        if (!CreateOrRecreateSwapchain()) return false;
        Res = vkAcquireNextImageKHR(GetDevice(), S.Handle, UINT64_MAX, Acquired, VK_NULL_HANDLE, &Index);
    }
    return Res == VK_SUCCESS || Res == VK_SUBOPTIMAL_KHR;
}

static ImageViewDesc PresentSourceViewDesc(const Image& Source) {
    ImageViewDesc ViewDesc{};
    ViewDesc.Type = VK_IMAGE_VIEW_TYPE_2D;
    ViewDesc.Format = (Source.Desc.Format == VK_FORMAT_R8G8B8A8_SRGB &&
                       (Source.Desc.Flags & VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT) != 0u)
                          ? VK_FORMAT_R8G8B8A8_UNORM
                          : Source.Desc.Format;
    ViewDesc.Aspect = VK_IMAGE_ASPECT_COLOR_BIT;
    return ViewDesc;
}

static ModPresentResult RunModPresentHooks(const SwapchainState& S, VkCommandBuffer Cb, Image& Source, uint32_t Width,
                                           uint32_t Height) {
    ModPresentResult Result;
    if (!ModRenderBridge::HasPresentCallbacks() || Source.Handle == VK_NULL_HANDLE ||
        (Source.Desc.Usage & VK_IMAGE_USAGE_SAMPLED_BIT) == 0u || Width == 0u || Height == 0u) {
        return Result;
    }
    if (IsGpuDirty()) {
        BarrierIfDirtyFor(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT |
                              VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                          VK_ACCESS_2_SHADER_SAMPLED_READ_BIT | VK_ACCESS_2_TRANSFER_READ_BIT |
                              VK_ACCESS_2_TRANSFER_WRITE_BIT);
    } else {
        SyncImageForRead(Source,
                         VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT |
                             VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                         VK_ACCESS_2_SHADER_SAMPLED_READ_BIT | VK_ACCESS_2_TRANSFER_READ_BIT);
    }
    const ImageViewDesc ViewDesc = PresentSourceViewDesc(Source);
    const VkImageView SrcView = GetImageView(Source, ViewDesc);
    if (SrcView == VK_NULL_HANDLE) return Result;

    SplatModPresentInfo Info{};
    Info.command_buffer = Cb;
    Info.src_image = Source.Handle;
    Info.src_view = SrcView;
    Info.src_format = static_cast<uint32_t>(ViewDesc.Format);
    Info.src_width = Width;
    Info.src_height = Height;
    Info.dst_width = S.Extent.width;
    Info.dst_height = S.Extent.height;
    Info.src_tex_width = Source.Desc.Width;
    Info.src_tex_height = Source.Desc.Height;
    Result.Has = ModRenderBridge::NotifyPresent(Info, Result.Out) && Result.Out.image != nullptr &&
                 Result.Out.width > 0u && Result.Out.height > 0u;
    return Result;
}

static void SyncSourceForPresent(Image& Source, bool DrawPresent) {
    if (IsGpuDirty()) {
        if (DrawPresent) {
            BarrierIfDirtyFor(VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        } else {
            BarrierIfDirtyFor(VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                              VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT);
        }
    } else if (Source.Handle != VK_NULL_HANDLE) {
        SyncImageForRead(Source,
                         DrawPresent ? VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT : VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                         DrawPresent ? VK_ACCESS_2_SHADER_SAMPLED_READ_BIT : VK_ACCESS_2_TRANSFER_READ_BIT);
    }
}

static VkImageMemoryBarrier2 MakeTargetBarrier(VkImage Target, bool DrawPresent) {
    VkImageMemoryBarrier2 ToTarget{};
    ToTarget.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
    ToTarget.srcStageMask = VK_PIPELINE_STAGE_2_NONE;
    ToTarget.dstStageMask =
        DrawPresent ? VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT : VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
    ToTarget.dstAccessMask = DrawPresent
                                 ? (VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT)
                                 : VK_ACCESS_2_TRANSFER_WRITE_BIT;
    ToTarget.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    ToTarget.newLayout = DrawPresent ? VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    ToTarget.srcQueueFamilyIndex = ToTarget.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    ToTarget.image = Target;
    ToTarget.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0u, 1u, 0u, 1u};
    return ToTarget;
}

static void PipelineBarrier(VkCommandBuffer Cb, const VkImageMemoryBarrier2& Barrier) {
    VkDependencyInfo Dep{};
    Dep.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    Dep.imageMemoryBarrierCount = 1u;
    Dep.pImageMemoryBarriers = &Barrier;
    vkCmdPipelineBarrier2(Cb, &Dep);
}

struct PresentFrame {
    VkCommandBuffer Cb{VK_NULL_HANDLE};
    VkImage Target{VK_NULL_HANDLE};
    VkImageView TargetView{VK_NULL_HANDLE};
    VkImageMemoryBarrier2 ToTarget{};
    ImDrawData* Overlay{nullptr};
    bool OverlayHasDraws{false};
    bool DrawPresent{false};
    VkImageLayout LastLayout{VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL};
};

static void BlitToTarget(const SwapchainState& S, PresentFrame& F, VkImage BlitImage, uint32_t BlitW, uint32_t BlitH) {
    if (F.DrawPresent) {
        VkImageMemoryBarrier2 ToDst = F.ToTarget;
        ToDst.srcStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
        ToDst.dstStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
        ToDst.dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        ToDst.oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        ToDst.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        PipelineBarrier(F.Cb, ToDst);
    }
    const VkFilter BlitFilter =
        (BlitW == S.Extent.width && BlitH == S.Extent.height) ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
    VkImageBlit Blit{};
    Blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0u, 0u, 1u};
    Blit.srcOffsets[1] = {int32_t(BlitW), int32_t(BlitH), 1};
    Blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0u, 0u, 1u};
    Blit.dstOffsets[1] = {int32_t(S.Extent.width), int32_t(S.Extent.height), 1};
    vkCmdBlitImage(F.Cb, BlitImage, VK_IMAGE_LAYOUT_GENERAL, F.Target, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1u, &Blit,
                   BlitFilter);
}

static bool TryDrawPresentPass(const SwapchainState& S, const PresentFrame& F, const ModPresentResult& Mod,
                               Image& Source, uint32_t Width, uint32_t Height) {
    if (!F.DrawPresent) return false;
    if (!Mod.Has) {
        return TryPresentDraw(F.Cb, F.TargetView, S.Format, S.Extent, Source, Width, Height, F.OverlayHasDraws);
    }
    const SplatModPresentOutput& Out = Mod.Out;
    return TryPresentDrawView(F.Cb, F.TargetView, S.Format, S.Extent, reinterpret_cast<VkImageView>(Out.view),
                              Out.tex_width ? Out.tex_width : Out.width, Out.tex_height ? Out.tex_height : Out.height,
                              Out.width, Out.height, F.OverlayHasDraws);
}

static void RecordPresentContent(const SwapchainState& S, PresentFrame& F, const ModPresentResult& Mod, Image& Source,
                                 uint32_t Width, uint32_t Height) {
    const VkImage BlitImage = Mod.Has ? reinterpret_cast<VkImage>(Mod.Out.image) : Source.Handle;
    const uint32_t BlitW = Mod.Has ? Mod.Out.width : Width;
    const uint32_t BlitH = Mod.Has ? Mod.Out.height : Height;
    bool MergedOverlayDrawn = false;
    if (TryDrawPresentPass(S, F, Mod, Source, Width, Height)) {
        F.LastLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        if (F.OverlayHasDraws) {
            MergedOverlayDrawn = Ui::RenderOverlayDrawDataInActivePass(F.Overlay, F.Cb);
            vkCmdEndRendering(F.Cb);
        }
    } else if (BlitImage != VK_NULL_HANDLE && BlitW > 0u && BlitH > 0u) {
        BlitToTarget(S, F, BlitImage, BlitW, BlitH);
    } else {
        const VkClearColorValue Black{};
        const VkImageSubresourceRange Range{VK_IMAGE_ASPECT_COLOR_BIT, 0u, 1u, 0u, 1u};
        vkCmdClearColorImage(F.Cb, F.Target, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &Black, 1u, &Range);
    }
    if (F.OverlayHasDraws && !MergedOverlayDrawn &&
        Ui::RenderOverlayDrawData(F.Overlay, F.Cb, F.Target, F.TargetView, S.Extent, F.LastLayout)) {
        F.LastLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    }
}

static Buffer RecordReadback(const SwapchainState& S, PresentFrame& F) {
    const VkExtent2D Extent = S.Extent;
    Buffer Readback = CreateBuffer(VkDeviceSize(Extent.width) * Extent.height * 4u, VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                                   MemoryUse::Readback);
    const bool FromColor = F.LastLayout == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    VkImageMemoryBarrier2 ToRead = F.ToTarget;
    ToRead.srcStageMask =
        FromColor ? VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT : VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
    ToRead.srcAccessMask = FromColor ? VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT : VK_ACCESS_2_TRANSFER_WRITE_BIT;
    ToRead.dstStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
    ToRead.dstAccessMask = VK_ACCESS_2_TRANSFER_READ_BIT;
    ToRead.oldLayout = F.LastLayout;
    ToRead.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    PipelineBarrier(F.Cb, ToRead);
    VkBufferImageCopy Region{};
    Region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0u, 0u, 1u};
    Region.imageExtent = {Extent.width, Extent.height, 1u};
    vkCmdCopyImageToBuffer(F.Cb, F.Target, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, Readback.Handle, 1u, &Region);

    VkMemoryBarrier2 Host{};
    Host.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
    Host.srcStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
    Host.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    Host.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT;
    Host.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
    VkDependencyInfo HostDep{};
    HostDep.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    HostDep.memoryBarrierCount = 1u;
    HostDep.pMemoryBarriers = &Host;
    vkCmdPipelineBarrier2(F.Cb, &HostDep);
    F.LastLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    return Readback;
}

static void RecordTransitionToPresent(PresentFrame& F) {
    VkImageMemoryBarrier2 ToPresent = F.ToTarget;
    const bool FromColor = F.LastLayout == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    ToPresent.srcStageMask =
        FromColor ? VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT : VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
    ToPresent.srcAccessMask =
        FromColor ? VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT
                  : ((F.LastLayout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL) ? VK_ACCESS_2_TRANSFER_WRITE_BIT : 0u);
    ToPresent.dstStageMask = VK_PIPELINE_STAGE_2_NONE;
    ToPresent.dstAccessMask = 0u;
    ToPresent.oldLayout = F.LastLayout;
    ToPresent.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    PipelineBarrier(F.Cb, ToPresent);
}

static void StoreReadback(SwapchainState& S, Buffer& Readback, uint64_t Serial) {
    if (Readback.Handle == VK_NULL_HANDLE) return;
    if (WaitSerial(Serial) && InvalidateMappedMemory(Readback.Memory)) {
        S.LastPresentWidth = S.Extent.width;
        S.LastPresentHeight = S.Extent.height;
        S.LastPresent.assign(Readback.Memory.Mapped,
                             Readback.Memory.Mapped + size_t(S.Extent.width) * S.Extent.height * 4u);
        if (S.Format == VK_FORMAT_B8G8R8A8_UNORM || S.Format == VK_FORMAT_B8G8R8A8_SRGB) {
            for (size_t I = 0u; I < S.LastPresent.size(); I += 4u) std::swap(S.LastPresent[I], S.LastPresent[I + 2u]);
        }
    }
    DestroyBuffer(Readback);
}

static bool QueuePresent(SwapchainState& S, VkSemaphore Rendered, uint32_t Index) {
    VkPresentInfoKHR PresentInfo{};
    PresentInfo.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    PresentInfo.waitSemaphoreCount = 1u;
    PresentInfo.pWaitSemaphores = &Rendered;
    PresentInfo.swapchainCount = 1u;
    PresentInfo.pSwapchains = &S.Handle;
    PresentInfo.pImageIndices = &Index;
    VkResult Res = VK_SUCCESS;
    {
        std::lock_guard QueueLock(GetDeviceState().QueueMutex);
        Res = vkQueuePresentKHR(GetQueue(), &PresentInfo);
        ++S.PresentCount;
        if (Res == VK_ERROR_OUT_OF_DATE_KHR || Res == VK_SUBOPTIMAL_KHR) vkQueueWaitIdle(GetQueue());
    }
    if (Res == VK_ERROR_OUT_OF_DATE_KHR || Res == VK_SUBOPTIMAL_KHR) CreateOrRecreateSwapchain();
    PollCompletedSubmissions();
    return Res == VK_SUCCESS || Res == VK_SUBOPTIMAL_KHR;
}

static ImDrawData* BeginOverlay(const SwapchainState& S) {
    if (S.CapturePresents) return nullptr;
    if (!Ui::EnsureOverlayReady(GetWindow(), GetInstance(), GetPhysicalDevice(), GetDevice(), GetQueueFamily(),
                                GetQueue(), S.Format, static_cast<uint32_t>(S.Images.size()))) {
        return nullptr;
    }
    return Ui::BeginOverlayFrame(S.Extent);
}

} // namespace Detail

bool PresentImage(Image& Source, uint32_t Width, uint32_t Height) {
    auto& S = Detail::GetSwapState();
    if (S.CapturePresents) {
        S.LastPresent.clear();
        S.LastPresentWidth = S.LastPresentHeight = 0u;
    }
    LeaveActiveRendering();
    if (GetSurface() == VK_NULL_HANDLE || !GetWindow()) return false;
    if (!Detail::EnsureSwapchainMatchesWindow(S)) return false;

    auto& SlotSerial = S.SlotSerial[S.Slot];
    if (SlotSerial != 0u) WaitSerial(SlotSerial);
    VkSemaphore Acquired = S.Acquired[S.Slot];
    uint32_t Index = 0u;
    if (!Detail::AcquireSwapchainImage(S, Acquired, Index)) return false;

    Detail::PresentFrame F;
    F.Cb = GetCommandBuffer();
    const Detail::ModPresentResult Mod = Detail::RunModPresentHooks(S, F.Cb, Source, Width, Height);
    F.DrawPresent = Mod.Has ? (Mod.Out.view != nullptr && Detail::CanPresentDrawView())
                            : ((Width > 0u && Height > 0u) && Detail::CanPresentDraw(Source));
    if (!Mod.Has) Detail::SyncSourceForPresent(Source, F.DrawPresent);

    F.Target = S.Images[Index];
    F.TargetView = Detail::SwapchainImageView(Index);
    F.ToTarget = Detail::MakeTargetBarrier(F.Target, F.DrawPresent);
    Detail::PipelineBarrier(F.Cb, F.ToTarget);

    F.Overlay = Detail::BeginOverlay(S);
    F.OverlayHasDraws = Ui::HasOverlayDrawData(F.Overlay);
    Detail::RecordPresentContent(S, F, Mod, Source, Width, Height);

    Buffer Readback{};
    if (S.CapturePresents) Readback = Detail::RecordReadback(S, F);
    Detail::RecordTransitionToPresent(F);

    FlushQueuedDeferredCleanups();

    VkSemaphore Rendered = S.Rendered[Index];
    const uint64_t Serial = SubmitWithSemaphores(
        &Acquired, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, &Rendered);
    Detail::StoreReadback(S, Readback, Serial);

    SlotSerial = Serial;
    S.Slot = (S.Slot + 1u) % static_cast<unsigned>(S.Acquired.size());
    return Detail::QueuePresent(S, Rendered, Index);
}

} // namespace SplatPortEngine::Renderer::Vulkan
