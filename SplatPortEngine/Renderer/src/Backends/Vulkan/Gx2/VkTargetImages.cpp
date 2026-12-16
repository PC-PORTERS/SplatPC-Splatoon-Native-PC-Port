#include "Gx2/RenderApi.hpp"
#include "Backends/Vulkan/Resolution.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/VkHazardTracker.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkImages.hpp"
#include "Backends/Vulkan/VkMemory.hpp"
#include "Backends/Vulkan/VkSync.hpp"

#include <algorithm>
#include <cstring>
#include <vector>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

namespace TargetImageDetail {
bool ClearColorAsDepth{false};
std::vector<ColorImageKey> ColorAsDepthKeys;
::SplatPortEngine::Renderer::Vulkan::Buffer AliasStaging{};
} // namespace TargetImageDetail

void CaptureColorAsDepthKey(const ColorImageKey& Key) {
    if (TargetImageDetail::ClearColorAsDepth &&
        std::find(TargetImageDetail::ColorAsDepthKeys.begin(), TargetImageDetail::ColorAsDepthKeys.end(), Key) ==
            TargetImageDetail::ColorAsDepthKeys.end()) {
        TargetImageDetail::ColorAsDepthKeys.push_back(Key);
    }
}

static void CopyDepthToColorAlias(DepthTarget& Depth, ColorTarget& Color) {
    const VkFormat Df = Depth.Format;
    const VkFormat Cf = Color.Img.Desc.Format;
    const uint32_t Bpp = (Df == VK_FORMAT_D32_SFLOAT && Cf == VK_FORMAT_R32_SFLOAT) ? 4u
                         : (Df == VK_FORMAT_D16_UNORM && Cf == VK_FORMAT_R16_UNORM) ? 2u
                                                                                    : 0u;
    if (!Bpp || Depth.Img.Desc.Width != Color.Img.Desc.Width || Depth.Img.Desc.Height != Color.Img.Desc.Height) return;

    const VkDeviceSize Bytes = VkDeviceSize(Depth.Img.Desc.Width) * Depth.Img.Desc.Height * Bpp;
    if (TargetImageDetail::AliasStaging.Size < Bytes) {
        if (TargetImageDetail::AliasStaging.Handle)
            ::SplatPortEngine::Renderer::Vulkan::DestroyBuffer(TargetImageDetail::AliasStaging);
        TargetImageDetail::AliasStaging = ::SplatPortEngine::Renderer::Vulkan::CreateBuffer(
            Bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
            ::SplatPortEngine::Renderer::Vulkan::MemoryUse::DeviceLocal);
        if (!TargetImageDetail::AliasStaging.Handle) return;
    }

    EndRendering();
    VkCommandBuffer Cb = ::SplatPortEngine::Renderer::Vulkan::GetCommandBuffer();
    ::SplatPortEngine::Renderer::Vulkan::SyncImageForRead(Depth.Img, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                                                          VK_ACCESS_2_TRANSFER_READ_BIT);
    ::SplatPortEngine::Renderer::Vulkan::SyncImageForWrite(Color.Img, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                                                           VK_ACCESS_2_TRANSFER_WRITE_BIT, true);
    VkBufferImageCopy Region{};
    Region.imageSubresource = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 0, 1};
    Region.imageExtent = {Depth.Img.Desc.Width, Depth.Img.Desc.Height, 1};
    vkCmdCopyImageToBuffer(Cb, Depth.Img.Handle, VK_IMAGE_LAYOUT_GENERAL, TargetImageDetail::AliasStaging.Handle, 1,
                           &Region);

    VkMemoryBarrier Barrier{};
    Barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
    Barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    Barrier.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    vkCmdPipelineBarrier(Cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &Barrier, 0, nullptr,
                         0, nullptr);
    Region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    vkCmdCopyBufferToImage(Cb, TargetImageDetail::AliasStaging.Handle, Color.Img.Handle, VK_IMAGE_LAYOUT_GENERAL, 1,
                           &Region);
    ::SplatPortEngine::Renderer::Vulkan::NoteImageTransferWrite(Color.Img);
}

void UploadImageSpan(::SplatPortEngine::Renderer::Vulkan::Image& Image, uint32_t Level, uint32_t FirstLayer,
                     uint32_t Layers, uint32_t Width, uint32_t Height, uint32_t Depth,
                     const ::SplatPortEngine::Renderer::Vulkan::UploadSpan& Span) {
    if (!Image.Handle || !Span.Data || !Span.Size || !Span.BufferHandle) return;
    EndRendering();
    VkCommandBuffer Cb = ::SplatPortEngine::Renderer::Vulkan::GetCommandBuffer();
    ::SplatPortEngine::Renderer::Vulkan::SyncImageForWrite(Image, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                                                           VK_ACCESS_2_TRANSFER_WRITE_BIT, false);
    const VkImageAspectFlags Aspect =
        (Image.Aspect & VK_IMAGE_ASPECT_DEPTH_BIT) ? VkImageAspectFlags(VK_IMAGE_ASPECT_DEPTH_BIT) : Image.Aspect;
    const bool Is3d = (Image.Desc.Type == VK_IMAGE_TYPE_3D);
    VkBufferImageCopy Region{};
    Region.bufferOffset = Span.Offset;
    Region.imageSubresource = {Aspect, Level, Is3d ? 0u : FirstLayer, Is3d ? 1u : Layers};
    Region.imageExtent = {Width, Height, Is3d ? std::max(1u, Depth) : 1u};
    vkCmdCopyBufferToImage(Cb, Span.BufferHandle, Image.Handle, VK_IMAGE_LAYOUT_GENERAL, 1, &Region);
    ::SplatPortEngine::Renderer::Vulkan::NoteImageTransferWrite(Image);
}

void UploadImageLevel(::SplatPortEngine::Renderer::Vulkan::Image& Image, uint32_t Level, uint32_t FirstLayer,
                      uint32_t Layers, uint32_t Width, uint32_t Height, uint32_t Depth, const void* Data, size_t Bytes,
                      VkImageAspectFlags Aspect) {
    if (!Image.Handle || !Data || !Bytes) return;
    std::vector<uint8_t> Resized;
    const uint32_t NativeW = std::max(1u, Image.Desc.Width >> Level);
    const uint32_t NativeH = std::max(1u, Image.Desc.Height >> Level);
    if (Layers == 1u && Depth == 1u && (Width != NativeW || Height != NativeH) &&
        !::SplatPortEngine::Renderer::Vulkan::FormatIsCompressed(Image.Desc.Format)) {
        const uint32_t Bpp = ::SplatPortEngine::Renderer::Vulkan::FormatBlockBytes(
            Image.Desc.Format, Aspect ? Aspect : VkImageAspectFlags(VK_IMAGE_ASPECT_COLOR_BIT));
        if (!Width || !Height || !Bpp || uint64_t(Width) * Height * Bpp > Bytes) return;
        Resized = Renderer::Gx2::ResizeTexels(static_cast<const uint8_t*>(Data), Width, Height, NativeW, NativeH, Bpp);
        Data = Resized.data();
        Bytes = Resized.size();
        Width = NativeW;
        Height = NativeH;
    }
    const auto Span = ::SplatPortEngine::Renderer::Vulkan::AllocateUpload(Bytes, 16);
    if (!Span.Data) return;
    std::memcpy(Span.Data, Data, Bytes);
    EndRendering();
    VkCommandBuffer Cb = ::SplatPortEngine::Renderer::Vulkan::GetCommandBuffer();
    ::SplatPortEngine::Renderer::Vulkan::SyncImageForWrite(Image, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                                                           VK_ACCESS_2_TRANSFER_WRITE_BIT, false);
    const VkImageAspectFlags ImgAspect =
        Aspect ? Aspect
               : ((Image.Aspect & VK_IMAGE_ASPECT_DEPTH_BIT) ? VkImageAspectFlags(VK_IMAGE_ASPECT_DEPTH_BIT)
                                                             : Image.Aspect);
    const bool Is3d = (Image.Desc.Type == VK_IMAGE_TYPE_3D);
    VkBufferImageCopy Region{};
    Region.bufferOffset = Span.Offset;
    Region.imageSubresource = {ImgAspect, Level, Is3d ? 0u : FirstLayer, Is3d ? 1u : Layers};
    Region.imageExtent = {Width, Height, Is3d ? std::max(1u, Depth) : 1u};
    vkCmdCopyBufferToImage(Cb, Span.BufferHandle, Image.Handle, VK_IMAGE_LAYOUT_GENERAL, 1, &Region);
    ::SplatPortEngine::Renderer::Vulkan::NoteImageTransferWrite(Image);
}

void ClearImageColor(::SplatPortEngine::Renderer::Vulkan::Image& Image, const VkClearColorValue& Value) {
    if (!Image.Handle) return;
    EndRendering();
    VkCommandBuffer Cb = ::SplatPortEngine::Renderer::Vulkan::GetCommandBuffer();
    if (::SplatPortEngine::Renderer::Vulkan::FormatIsCompressed(Image.Desc.Format)) {
        const uint32_t Bpb =
            ::SplatPortEngine::Renderer::Vulkan::FormatBlockBytes(Image.Desc.Format, VK_IMAGE_ASPECT_COLOR_BIT);
        const uint32_t Layers = std::max(1u, Image.Desc.Layers);
        uint32_t MaxMipBytes = 0u;
        for (uint32_t M = 0u; M < std::max(1u, Image.Desc.Levels); ++M) {
            const uint32_t Mw = std::max(1u, Image.Desc.Width >> M);
            const uint32_t Mh = std::max(1u, Image.Desc.Height >> M);
            const uint32_t Bytes = ((Mw + 3u) / 4u) * ((Mh + 3u) / 4u) * Bpb * Layers;
            MaxMipBytes = std::max(MaxMipBytes, Bytes);
        }
        const auto Zero = ::SplatPortEngine::Renderer::Vulkan::AllocateUpload(std::max(16u, MaxMipBytes), 16u);
        if (!Zero.Data) return;
        std::memset(Zero.Data, 0, Zero.Size);
        ::SplatPortEngine::Renderer::Vulkan::SyncImageForWrite(Image, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                                                               VK_ACCESS_2_TRANSFER_WRITE_BIT, true);
        std::vector<VkBufferImageCopy> Regions;
        Regions.reserve(std::max(1u, Image.Desc.Levels));
        for (uint32_t M = 0u; M < std::max(1u, Image.Desc.Levels); ++M) {
            VkBufferImageCopy R{};
            R.bufferOffset = Zero.Offset;
            R.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, M, 0u, Layers};
            R.imageExtent = {std::max(1u, Image.Desc.Width >> M), std::max(1u, Image.Desc.Height >> M), 1u};
            Regions.push_back(R);
        }
        vkCmdCopyBufferToImage(Cb, Zero.BufferHandle, Image.Handle, VK_IMAGE_LAYOUT_GENERAL, uint32_t(Regions.size()),
                               Regions.data());
        ::SplatPortEngine::Renderer::Vulkan::NoteImageWriteStage(Image, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                                                                 VK_ACCESS_2_TRANSFER_WRITE_BIT);
        return;
    }
    ::SplatPortEngine::Renderer::Vulkan::SyncImageForWrite(Image, VK_PIPELINE_STAGE_2_CLEAR_BIT,
                                                           VK_ACCESS_2_TRANSFER_WRITE_BIT, true);
    const VkImageSubresourceRange Range{VK_IMAGE_ASPECT_COLOR_BIT, 0, VK_REMAINING_MIP_LEVELS, 0,
                                        VK_REMAINING_ARRAY_LAYERS};
    vkCmdClearColorImage(Cb, Image.Handle, VK_IMAGE_LAYOUT_GENERAL, &Value, 1, &Range);
    ::SplatPortEngine::Renderer::Vulkan::NoteImageWriteStage(Image, VK_PIPELINE_STAGE_2_CLEAR_BIT,
                                                             VK_ACCESS_2_TRANSFER_WRITE_BIT);
}

void ClearImageDepth(::SplatPortEngine::Renderer::Vulkan::Image& Image, float Depth, uint32_t Stencil) {
    if (!Image.Handle) return;
    EndRendering();
    VkCommandBuffer Cb = ::SplatPortEngine::Renderer::Vulkan::GetCommandBuffer();
    ::SplatPortEngine::Renderer::Vulkan::SyncImageForWrite(Image, VK_PIPELINE_STAGE_2_CLEAR_BIT,
                                                           VK_ACCESS_2_TRANSFER_WRITE_BIT, true);
    const VkClearDepthStencilValue ClearVal{Depth, Stencil};
    const VkImageSubresourceRange Range{Image.Aspect, 0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS};
    vkCmdClearDepthStencilImage(Cb, Image.Handle, VK_IMAGE_LAYOUT_GENERAL, &ClearVal, 1, &Range);
    ::SplatPortEngine::Renderer::Vulkan::NoteImageWriteStage(Image, VK_PIPELINE_STAGE_2_CLEAR_BIT,
                                                             VK_ACCESS_2_TRANSFER_WRITE_BIT);
}

void FlushPendingColorClear(ColorTarget& Target) {
    if (!Target.PendingClear) return;
    Target.PendingClear = false;
    ClearImageColor(Target.Img, Target.PendingClearColor);
}

void FlushPendingDepthClear(DepthTarget& Target) {
    if (!Target.PendingDepthClear && !Target.PendingStencilClear) return;
    const VkImageAspectFlags Aspect =
        (Target.PendingDepthClear ? VkImageAspectFlags(VK_IMAGE_ASPECT_DEPTH_BIT) : 0u) |
        ((Target.PendingStencilClear && Target.Stencil) ? VkImageAspectFlags(VK_IMAGE_ASPECT_STENCIL_BIT) : 0u);
    const float Depth = Target.PendingClearDepth;
    const uint32_t Stencil = Target.PendingClearStencil;
    Target.PendingDepthClear = false;
    Target.PendingStencilClear = false;
    if (!Aspect || !Target.Img.Handle) return;
    EndRendering();
    VkCommandBuffer Cb = ::SplatPortEngine::Renderer::Vulkan::GetCommandBuffer();
    ::SplatPortEngine::Renderer::Vulkan::SyncImageForWrite(Target.Img, VK_PIPELINE_STAGE_2_CLEAR_BIT,
                                                           VK_ACCESS_2_TRANSFER_WRITE_BIT, Aspect == Target.Img.Aspect);
    const VkClearDepthStencilValue ClearVal{Depth, Stencil};
    const VkImageSubresourceRange Range{Aspect, 0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS};
    vkCmdClearDepthStencilImage(Cb, Target.Img.Handle, VK_IMAGE_LAYOUT_GENERAL, &ClearVal, 1, &Range);
    ::SplatPortEngine::Renderer::Vulkan::NoteImageWriteStage(Target.Img, VK_PIPELINE_STAGE_2_CLEAR_BIT,
                                                             VK_ACCESS_2_TRANSFER_WRITE_BIT);
}

void FlushAllPendingClears() {
    auto& S = State();
    if (!S.HasPendingTargetClears) return;
    S.HasPendingTargetClears = false;
    for (auto& [Key, Target] : S.CbMap) FlushPendingColorClear(Target);
    for (auto& [Key, Target] : S.DepthMap) FlushPendingDepthClear(Target);
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal

namespace SplatPortEngine::Renderer::Backends::Gx2 {

void SetSpecialState(uint32_t StateId, bool Enable) {
    if (StateId != 8u || !::SplatPortEngine::Renderer::Vulkan::IsDeviceReady()) return;
    if (Enable) {
        Internal::TargetImageDetail::ClearColorAsDepth = true;
        Internal::TargetImageDetail::ColorAsDepthKeys.clear();
        return;
    }
    if (!Internal::TargetImageDetail::ClearColorAsDepth) return;
    Internal::TargetImageDetail::ClearColorAsDepth = false;
    auto& S = Internal::State();
    for (const auto& Key : Internal::TargetImageDetail::ColorAsDepthKeys) {
        const auto DIt = S.DepthMap.find(Key);
        const auto CIt = S.CbMap.find(Key);
        if (DIt != S.DepthMap.end() && CIt != S.CbMap.end()) Internal::CopyDepthToColorAlias(DIt->second, CIt->second);
    }
    Internal::TargetImageDetail::ColorAsDepthKeys.clear();
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2
