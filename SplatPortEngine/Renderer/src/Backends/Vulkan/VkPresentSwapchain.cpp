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

} // namespace Detail

bool PresentImage(Image& Source, uint32_t Width, uint32_t Height) {
    auto& S = Detail::GetSwapState();
    if (S.CapturePresents) {
        S.LastPresent.clear();
        S.LastPresentWidth = S.LastPresentHeight = 0u;
    }
    LeaveActiveRendering();
    if (GetSurface() == VK_NULL_HANDLE || !GetWindow()) return false;

    int W = 0;
    int H = 0;
    SDL_GetWindowSizeInPixels(GetWindow(), &W, &H);
    if (W <= 0 || H <= 0) return false;
    const bool WantGsync = Ui::GetDisplayConfig().Gsync.load(std::memory_order_relaxed);
    if (S.Handle == VK_NULL_HANDLE || uint32_t(W) != S.Extent.width || uint32_t(H) != S.Extent.height ||
        S.Gsync != WantGsync) {
        {
            std::lock_guard QueueLock(Detail::GetDeviceState().QueueMutex);
            vkQueueWaitIdle(GetQueue());
        }
        if (!CreateOrRecreateSwapchain()) return false;
    }

    auto& SlotSerial = S.SlotSerial[S.Slot];
    if (SlotSerial != 0u) WaitSerial(SlotSerial);
    VkSemaphore Acquired = S.Acquired[S.Slot];
    uint32_t Index = 0u;
    VkResult Res = vkAcquireNextImageKHR(GetDevice(), S.Handle, UINT64_MAX, Acquired, VK_NULL_HANDLE, &Index);
    if (Res == VK_ERROR_OUT_OF_DATE_KHR) {
        {
            std::lock_guard QueueLock(Detail::GetDeviceState().QueueMutex);
            vkQueueWaitIdle(GetQueue());
        }
        if (!CreateOrRecreateSwapchain()) return false;
        Res = vkAcquireNextImageKHR(GetDevice(), S.Handle, UINT64_MAX, Acquired, VK_NULL_HANDLE, &Index);
    }
    if (Res != VK_SUCCESS && Res != VK_SUBOPTIMAL_KHR) return false;

    VkCommandBuffer Cb = GetCommandBuffer();
    SplatModPresentOutput ModOut{};
    bool HasModOut = false;
    if (ModRenderBridge::HasPresentCallbacks() && Source.Handle != VK_NULL_HANDLE && Width > 0u && Height > 0u) {
        if (IsGpuDirty()) {
            BarrierIfDirtyFor(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        } else {
            SyncImageForRead(Source, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        }
        ImageViewDesc ViewDesc{};
        ViewDesc.Type = VK_IMAGE_VIEW_TYPE_2D;
        ViewDesc.Format = (Source.Desc.Format == VK_FORMAT_R8G8B8A8_SRGB &&
                           (Source.Desc.Flags & VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT) != 0u)
                              ? VK_FORMAT_R8G8B8A8_UNORM
                              : Source.Desc.Format;
        ViewDesc.Aspect = VK_IMAGE_ASPECT_COLOR_BIT;
        const VkImageView SrcView = GetImageView(Source, ViewDesc);
        if (SrcView != VK_NULL_HANDLE) {
            SplatModPresentInfo PresentInfo{};
            PresentInfo.command_buffer = Cb;
            PresentInfo.src_image = Source.Handle;
            PresentInfo.src_view = SrcView;
            PresentInfo.src_format = static_cast<uint32_t>(ViewDesc.Format);
            PresentInfo.src_width = Width;
            PresentInfo.src_height = Height;
            PresentInfo.dst_width = S.Extent.width;
            PresentInfo.dst_height = S.Extent.height;
            PresentInfo.src_tex_width = Source.Desc.Width;
            PresentInfo.src_tex_height = Source.Desc.Height;
            HasModOut = ModRenderBridge::NotifyPresent(PresentInfo, ModOut) && ModOut.image != nullptr;
        }
    }

    const bool DrawPresent = HasModOut ? (ModOut.view != nullptr && Detail::CanPresentDrawView())
                                       : ((Width > 0u && Height > 0u) && Detail::CanPresentDraw(Source));
    if (!HasModOut) {
        if (IsGpuDirty()) {
            if (DrawPresent) {
                BarrierIfDirtyFor(VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
            } else {
                BarrierIfDirtyFor(VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                                  VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT);
            }
        } else if (Source.Handle != VK_NULL_HANDLE) {
            SyncImageForRead(
                Source, DrawPresent ? VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT : VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                DrawPresent ? VK_ACCESS_2_SHADER_SAMPLED_READ_BIT : VK_ACCESS_2_TRANSFER_READ_BIT);
        }
    }
    VkImage Target = S.Images[Index];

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
    VkDependencyInfo Dep{};
    Dep.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    Dep.imageMemoryBarrierCount = 1u;
    Dep.pImageMemoryBarriers = &ToTarget;
    vkCmdPipelineBarrier2(Cb, &Dep);

    ImDrawData* Overlay = nullptr;
    if (!S.CapturePresents &&
        Ui::EnsureOverlayReady(GetWindow(), GetInstance(), GetPhysicalDevice(), GetDevice(), GetQueueFamily(),
                               GetQueue(), S.Format, static_cast<uint32_t>(S.Images.size()))) {
        Overlay = Ui::BeginOverlayFrame(S.Extent);
    }
    const bool OverlayHasDraws = Ui::HasOverlayDrawData(Overlay);

    VkImageLayout LastLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    VkClearColorValue Black{};
    VkImageSubresourceRange Range{VK_IMAGE_ASPECT_COLOR_BIT, 0u, 1u, 0u, 1u};
    bool MergedOverlayDrawn = false;
    const VkImage BlitImage = HasModOut ? reinterpret_cast<VkImage>(ModOut.image) : Source.Handle;
    const uint32_t BlitW = HasModOut ? ModOut.width : Width;
    const uint32_t BlitH = HasModOut ? ModOut.height : Height;
    const bool PresentDrawOk =
        DrawPresent && (HasModOut ? Detail::TryPresentDrawView(Cb, Detail::SwapchainImageView(Index), S.Format,
                                                               S.Extent, reinterpret_cast<VkImageView>(ModOut.view),
                                                               ModOut.tex_width ? ModOut.tex_width : ModOut.width,
                                                               ModOut.tex_height ? ModOut.tex_height : ModOut.height,
                                                               BlitW, BlitH, OverlayHasDraws)
                                  : Detail::TryPresentDraw(Cb, Detail::SwapchainImageView(Index), S.Format, S.Extent,
                                                           Source, Width, Height, OverlayHasDraws));
    if (PresentDrawOk) {
        LastLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        if (OverlayHasDraws) {
            MergedOverlayDrawn = Ui::RenderOverlayDrawDataInActivePass(Overlay, Cb);
            vkCmdEndRendering(Cb);
        }
    } else if (BlitImage != VK_NULL_HANDLE && BlitW > 0u && BlitH > 0u) {
        if (DrawPresent) {
            VkImageMemoryBarrier2 ToDst = ToTarget;
            ToDst.srcStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
            ToDst.dstStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
            ToDst.dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
            ToDst.oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            ToDst.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            Dep.pImageMemoryBarriers = &ToDst;
            vkCmdPipelineBarrier2(Cb, &Dep);
        }
        const VkFilter BlitFilter =
            (BlitW == S.Extent.width && BlitH == S.Extent.height) ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
        VkImageBlit Blit{};
        Blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0u, 0u, 1u};
        Blit.srcOffsets[1] = {int32_t(BlitW), int32_t(BlitH), 1};
        Blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0u, 0u, 1u};
        Blit.dstOffsets[1] = {int32_t(S.Extent.width), int32_t(S.Extent.height), 1};
        vkCmdBlitImage(Cb, BlitImage, VK_IMAGE_LAYOUT_GENERAL, Target, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1u, &Blit,
                       BlitFilter);
    } else {
        vkCmdClearColorImage(Cb, Target, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &Black, 1u, &Range);
    }

    if (OverlayHasDraws && !MergedOverlayDrawn) {
        if (Ui::RenderOverlayDrawData(Overlay, Cb, Target, Detail::SwapchainImageView(Index), S.Extent, LastLayout)) {
            LastLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        }
    }

    Buffer Readback{};
    const VkExtent2D Extent = S.Extent;
    if (S.CapturePresents) {
        Readback = CreateBuffer(VkDeviceSize(Extent.width) * Extent.height * 4u, VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                                MemoryUse::Readback);
        VkImageMemoryBarrier2 ToRead = ToTarget;
        ToRead.srcStageMask = (LastLayout == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL)
                                  ? VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT
                                  : VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
        ToRead.srcAccessMask = (LastLayout == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL)
                                   ? VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT
                                   : VK_ACCESS_2_TRANSFER_WRITE_BIT;
        ToRead.dstStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
        ToRead.dstAccessMask = VK_ACCESS_2_TRANSFER_READ_BIT;
        ToRead.oldLayout = LastLayout;
        ToRead.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        Dep.pImageMemoryBarriers = &ToRead;
        vkCmdPipelineBarrier2(Cb, &Dep);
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
    }

    VkImageMemoryBarrier2 ToPresent = ToTarget;
    ToPresent.srcStageMask = (LastLayout == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL)
                                 ? VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT
                                 : VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
    ToPresent.srcAccessMask =
        (LastLayout == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL)
            ? VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT
            : ((LastLayout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL) ? VK_ACCESS_2_TRANSFER_WRITE_BIT : 0u);
    ToPresent.dstStageMask = VK_PIPELINE_STAGE_2_NONE;
    ToPresent.dstAccessMask = 0u;
    ToPresent.oldLayout = LastLayout;
    ToPresent.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    Dep.pImageMemoryBarriers = &ToPresent;
    vkCmdPipelineBarrier2(Cb, &Dep);

    VkSemaphore Rendered = S.Rendered[Index];
    const uint64_t Serial = SubmitWithSemaphores(
        &Acquired, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, &Rendered);
    if (Readback.Handle != VK_NULL_HANDLE) {
        if (WaitSerial(Serial) && InvalidateMappedMemory(Readback.Memory)) {
            S.LastPresentWidth = Extent.width;
            S.LastPresentHeight = Extent.height;
            S.LastPresent.assign(Readback.Memory.Mapped,
                                 Readback.Memory.Mapped + size_t(Extent.width) * Extent.height * 4u);
            if (S.Format == VK_FORMAT_B8G8R8A8_UNORM || S.Format == VK_FORMAT_B8G8R8A8_SRGB) {
                for (size_t I = 0u; I < S.LastPresent.size(); I += 4u)
                    std::swap(S.LastPresent[I], S.LastPresent[I + 2u]);
            }
        }
        DestroyBuffer(Readback);
    }

    SlotSerial = Serial;
    S.Slot = (S.Slot + 1u) % static_cast<unsigned>(S.Acquired.size());

    VkPresentInfoKHR PresentInfo{};
    PresentInfo.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    PresentInfo.waitSemaphoreCount = 1u;
    PresentInfo.pWaitSemaphores = &Rendered;
    PresentInfo.swapchainCount = 1u;
    PresentInfo.pSwapchains = &S.Handle;
    PresentInfo.pImageIndices = &Index;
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
