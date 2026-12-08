#include "Backends/Vulkan/VkInternal.hpp"
#include "Backends/Vulkan/PresentFx.hpp"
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

static void WaitQueueAndRecreateSwapchain() {
    {
        std::lock_guard QueueLock(GetDeviceState().QueueMutex);
        vkQueueWaitIdle(GetQueue());
    }
}

static bool EnsureSwapchainReady(SwapchainState& S) {
    int W = 0;
    int H = 0;
    SDL_GetWindowSizeInPixels(GetWindow(), &W, &H);
    if (W <= 0 || H <= 0) return false;
    const bool WantGsync = Ui::GetDisplayConfig().Gsync.load(std::memory_order_relaxed);
    if (S.Handle == VK_NULL_HANDLE || uint32_t(W) != S.Extent.width || uint32_t(H) != S.Extent.height ||
        S.Gsync != WantGsync) {
        WaitQueueAndRecreateSwapchain();
        return CreateOrRecreateSwapchain();
    }
    return true;
}

static bool AcquireSwapchainImage(SwapchainState& S, VkSemaphore Acquired, uint32_t& OutIndex) {
    VkResult Res = vkAcquireNextImageKHR(GetDevice(), S.Handle, UINT64_MAX, Acquired, VK_NULL_HANDLE, &OutIndex);
    if (Res == VK_ERROR_OUT_OF_DATE_KHR) {
        WaitQueueAndRecreateSwapchain();
        if (!CreateOrRecreateSwapchain()) return false;
        Res = vkAcquireNextImageKHR(GetDevice(), S.Handle, UINT64_MAX, Acquired, VK_NULL_HANDLE, &OutIndex);
    }
    return Res == VK_SUCCESS || Res == VK_SUBOPTIMAL_KHR;
}

static void SyncPresentSource(Image& BlitSource, bool DrawPresent) {
    if (IsGpuDirty()) {
        if (DrawPresent) {
            BarrierIfDirtyFor(VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        } else {
            BarrierIfDirtyFor(VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                              VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT);
        }
    } else if (BlitSource.Handle != VK_NULL_HANDLE) {
        SyncImageForRead(BlitSource,
                         DrawPresent ? VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT : VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                         DrawPresent ? VK_ACCESS_2_SHADER_SAMPLED_READ_BIT : VK_ACCESS_2_TRANSFER_READ_BIT);
    }
}

static void TransitionPresentImage(VkCommandBuffer Cb, VkImage Target, VkImageLayout OldLayout, VkImageLayout NewLayout,
                                   VkPipelineStageFlags2 SrcStage, VkAccessFlags2 SrcAccess,
                                   VkPipelineStageFlags2 DstStage, VkAccessFlags2 DstAccess) {
    VkImageMemoryBarrier2 Barrier{};
    Barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
    Barrier.srcStageMask = SrcStage;
    Barrier.srcAccessMask = SrcAccess;
    Barrier.dstStageMask = DstStage;
    Barrier.dstAccessMask = DstAccess;
    Barrier.oldLayout = OldLayout;
    Barrier.newLayout = NewLayout;
    Barrier.srcQueueFamilyIndex = Barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    Barrier.image = Target;
    Barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0u, 1u, 0u, 1u};
    VkDependencyInfo Dep{};
    Dep.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    Dep.imageMemoryBarrierCount = 1u;
    Dep.pImageMemoryBarriers = &Barrier;
    vkCmdPipelineBarrier2(Cb, &Dep);
}

static VkImageLayout RecordPresentContent(VkCommandBuffer Cb, const SwapchainState& S, uint32_t Index,
                                          Image& BlitSource, uint32_t BlitW, uint32_t BlitH, bool DrawPresent,
                                          ImDrawData* Overlay) {
    VkImage Target = S.Images[Index];
    const bool OverlayHasDraws = Ui::HasOverlayDrawData(Overlay);
    VkImageLayout LastLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    bool MergedOverlayDrawn = false;

    if (DrawPresent &&
        TryPresentDraw(Cb, SwapchainImageView(Index), S.Format, S.Extent, BlitSource, BlitW, BlitH, OverlayHasDraws)) {
        LastLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        if (OverlayHasDraws) {
            MergedOverlayDrawn = Ui::RenderOverlayDrawDataInActivePass(Overlay, Cb);
            vkCmdEndRendering(Cb);
        }
    } else if (BlitSource.Handle != VK_NULL_HANDLE && BlitW > 0u && BlitH > 0u) {
        if (DrawPresent) {
            TransitionPresentImage(Cb, Target, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                                   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                   VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, 0u,
                                   VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
        }
        const VkFilter BlitFilter =
            (BlitW == S.Extent.width && BlitH == S.Extent.height) ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
        VkImageBlit Blit{};
        Blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0u, 0u, 1u};
        Blit.srcOffsets[1] = {int32_t(BlitW), int32_t(BlitH), 1};
        Blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0u, 0u, 1u};
        Blit.dstOffsets[1] = {int32_t(S.Extent.width), int32_t(S.Extent.height), 1};
        vkCmdBlitImage(Cb, BlitSource.Handle, VK_IMAGE_LAYOUT_GENERAL, Target, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1u,
                       &Blit, BlitFilter);
    } else {
        VkClearColorValue Black{};
        VkImageSubresourceRange Range{VK_IMAGE_ASPECT_COLOR_BIT, 0u, 1u, 0u, 1u};
        vkCmdClearColorImage(Cb, Target, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &Black, 1u, &Range);
    }

    if (OverlayHasDraws && !MergedOverlayDrawn) {
        if (Ui::RenderOverlayDrawData(Overlay, Cb, Target, SwapchainImageView(Index), S.Extent, LastLayout)) {
            LastLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        }
    }
    return LastLayout;
}

static Buffer RecordPresentReadback(VkCommandBuffer Cb, VkImage Target, VkExtent2D Extent, VkImageLayout& LastLayout) {
    Buffer Readback = CreateBuffer(VkDeviceSize(Extent.width) * Extent.height * 4u, VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                                   MemoryUse::Readback);
    const bool FromColor = (LastLayout == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    TransitionPresentImage(Cb, Target, LastLayout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                           FromColor ? VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT
                                     : VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                           FromColor ? VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT : VK_ACCESS_2_TRANSFER_WRITE_BIT,
                           VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
    VkBufferImageCopy Region{};
    Region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0u, 0u, 1u};
    Region.imageExtent = {Extent.width, Extent.height, 1u};
    vkCmdCopyImageToBuffer(Cb, Target, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, Readback.Handle, 1u, &Region);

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
    vkCmdPipelineBarrier2(Cb, &HostDep);
    LastLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    return Readback;
}

static void FinishPresentReadback(SwapchainState& S, Buffer& Readback, VkExtent2D Extent, uint64_t Serial) {
    if (Readback.Handle == VK_NULL_HANDLE) return;
    if (WaitSerial(Serial) && InvalidateMappedMemory(Readback.Memory)) {
        S.LastPresentWidth = Extent.width;
        S.LastPresentHeight = Extent.height;
        S.LastPresent.assign(Readback.Memory.Mapped,
                             Readback.Memory.Mapped + size_t(Extent.width) * Extent.height * 4u);
        if (S.Format == VK_FORMAT_B8G8R8A8_UNORM || S.Format == VK_FORMAT_B8G8R8A8_SRGB) {
            for (size_t I = 0u; I < S.LastPresent.size(); I += 4u) std::swap(S.LastPresent[I], S.LastPresent[I + 2u]);
        }
    }
    DestroyBuffer(Readback);
}

} // namespace Detail

bool PresentImage(Image& Source, uint32_t Width, uint32_t Height) {
    auto& S = Detail::GetSwapState();
    if (S.CapturePresents) {
        S.LastPresent.clear();
        S.LastPresentWidth = S.LastPresentHeight = 0u;
    }
    LeaveActiveRendering();
    if (GetSurface() == VK_NULL_HANDLE || !GetWindow() || !Detail::EnsureSwapchainReady(S)) return false;

    auto& SlotSerial = S.SlotSerial[S.Slot];
    if (SlotSerial != 0u) WaitSerial(SlotSerial);
    VkSemaphore Acquired = S.Acquired[S.Slot];
    uint32_t Index = 0u;
    if (!Detail::AcquireSwapchainImage(S, Acquired, Index)) return false;

    VkCommandBuffer Cb = GetCommandBuffer();
    const PresentFx::Output Fx = (Source.Handle != VK_NULL_HANDLE && Width > 0u && Height > 0u)
                                     ? PresentFx::Apply(Source, Width, Height, S.Extent.width, S.Extent.height)
                                     : PresentFx::Output{};
    Image& BlitSource = Fx.Img ? *const_cast<Image*>(Fx.Img) : Source;
    const uint32_t BlitW = Fx.Img ? Fx.Width : Width;
    const uint32_t BlitH = Fx.Img ? Fx.Height : Height;
    const bool DrawPresent = (BlitW > 0u && BlitH > 0u) && Detail::CanPresentDraw(BlitSource);
    Detail::SyncPresentSource(BlitSource, DrawPresent);

    VkImage Target = S.Images[Index];
    Detail::TransitionPresentImage(
        Cb, Target, VK_IMAGE_LAYOUT_UNDEFINED,
        DrawPresent ? VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        VK_PIPELINE_STAGE_2_NONE, 0u,
        DrawPresent ? VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT : VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
        DrawPresent ? (VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT)
                    : VK_ACCESS_2_TRANSFER_WRITE_BIT);

    ImDrawData* Overlay = nullptr;
    if (!S.CapturePresents &&
        Ui::EnsureOverlayReady(GetWindow(), GetInstance(), GetPhysicalDevice(), GetDevice(), GetQueueFamily(),
                               GetQueue(), S.Format, static_cast<uint32_t>(S.Images.size()))) {
        Overlay = Ui::BeginOverlayFrame(S.Extent);
    }

    VkImageLayout LastLayout =
        Detail::RecordPresentContent(Cb, S, Index, BlitSource, BlitW, BlitH, DrawPresent, Overlay);
    const VkExtent2D Extent = S.Extent;
    Buffer Readback = S.CapturePresents ? Detail::RecordPresentReadback(Cb, Target, Extent, LastLayout) : Buffer{};

    const bool FromColor = (LastLayout == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    const VkAccessFlags2 PresentSrcAccess =
        FromColor ? VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT
                  : ((LastLayout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL) ? VK_ACCESS_2_TRANSFER_WRITE_BIT : 0u);
    Detail::TransitionPresentImage(Cb, Target, LastLayout, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
                                   FromColor ? VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT
                                             : VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                                   PresentSrcAccess, VK_PIPELINE_STAGE_2_NONE, 0u);

    VkSemaphore Rendered = S.Rendered[Index];
    const uint64_t Serial = SubmitWithSemaphores(
        &Acquired, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, &Rendered);
    Detail::FinishPresentReadback(S, Readback, Extent, Serial);

    SlotSerial = Serial;
    S.Slot = (S.Slot + 1u) % static_cast<unsigned>(S.Acquired.size());

    VkPresentInfoKHR PresentInfo{};
    PresentInfo.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    PresentInfo.waitSemaphoreCount = 1u;
    PresentInfo.pWaitSemaphores = &Rendered;
    PresentInfo.swapchainCount = 1u;
    PresentInfo.pSwapchains = &S.Handle;
    PresentInfo.pImageIndices = &Index;
    VkResult Res = VK_SUCCESS;
    {
        std::lock_guard QueueLock(Detail::GetDeviceState().QueueMutex);
        Res = vkQueuePresentKHR(GetQueue(), &PresentInfo);
        ++S.PresentCount;
        if (Res == VK_ERROR_OUT_OF_DATE_KHR || Res == VK_SUBOPTIMAL_KHR) vkQueueWaitIdle(GetQueue());
    }
    if (Res == VK_ERROR_OUT_OF_DATE_KHR || Res == VK_SUBOPTIMAL_KHR) CreateOrRecreateSwapchain();
    Detail::PollCompletedSubmissions();
    return Res == VK_SUCCESS || Res == VK_SUBOPTIMAL_KHR;
}

} // namespace SplatPortEngine::Renderer::Vulkan
