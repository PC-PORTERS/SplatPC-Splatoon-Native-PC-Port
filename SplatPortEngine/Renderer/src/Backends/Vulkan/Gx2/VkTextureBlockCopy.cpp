#include "Backends/Vulkan/Gx2/VkTextureBlockCopy.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkHazardTracker.hpp"
#include "Backends/Vulkan/VkImages.hpp"
#include "Backends/Vulkan/VkMemory.hpp"
#include "Backends/Vulkan/VkSync.hpp"

#include <algorithm>
#include <climits>
#include <vector>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

namespace BlockCopyDetail {
struct DirectCopy {
    ColorTarget* Cb;
    uint32_t Mip;
    uint32_t Slice;
    VkExtent3D Extent;
};
::SplatPortEngine::Renderer::Vulkan::Buffer BlockStaging{};
std::vector<DirectCopy> Batch;
std::vector<uint32_t> DirtySubresources;
std::vector<uint32_t> BatchSubresources;
std::vector<::SplatPortEngine::Renderer::Vulkan::Image*> ReadImages;

bool HasSubresource(const std::vector<uint32_t>& Keys, uint32_t Key) {
    return std::find(Keys.begin(), Keys.end(), Key) != Keys.end();
}

void FlushDirectBatch(::SplatPortEngine::Renderer::Vulkan::Image& DstImg) {
    if (Batch.empty()) return;
    EndRendering();
    ReadImages.clear();
    ReadImages.reserve(Batch.size());
    for (const auto& Item : Batch) ReadImages.push_back(&Item.Cb->Img);
    ::SplatPortEngine::Renderer::Vulkan::SyncImagesForRead(
        ReadImages.data(), ReadImages.size(), VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
    ::SplatPortEngine::Renderer::Vulkan::SyncImageForWrite(DstImg, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                                                           VK_ACCESS_2_TRANSFER_WRITE_BIT, false);
    VkCommandBuffer Cmd = ::SplatPortEngine::Renderer::Vulkan::GetCommandBuffer();
    for (const auto& Item : Batch) {
        VkImageCopy Region{};
        Region.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0u, 0u, 1u};
        Region.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, Item.Mip, Item.Slice, 1u};
        Region.extent = Item.Extent;
        vkCmdCopyImage(Cmd, Item.Cb->Img.Handle, VK_IMAGE_LAYOUT_GENERAL, DstImg.Handle, VK_IMAGE_LAYOUT_GENERAL, 1,
                       &Region);
    }
    ::SplatPortEngine::Renderer::Vulkan::NoteImageTransferWrite(DstImg);
    Batch.clear();
    BatchSubresources.clear();
}
} // namespace BlockCopyDetail

void CopyBlockEncodedImage(::SplatPortEngine::Renderer::Vulkan::Image& Src, uint32_t SrcLevel, uint32_t SrcLayer,
                           uint32_t SrcW, uint32_t SrcH, ::SplatPortEngine::Renderer::Vulkan::Image& Dst,
                           uint32_t DstLevel, uint32_t DstLayer, uint32_t DstW, uint32_t DstH, uint32_t Block) {
    EndRendering();
    VkCommandBuffer CbCmd = ::SplatPortEngine::Renderer::Vulkan::GetCommandBuffer();
    ::SplatPortEngine::Renderer::Vulkan::SyncImageForRead(Src, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                                                          VK_ACCESS_2_TRANSFER_READ_BIT);
    ::SplatPortEngine::Renderer::Vulkan::SyncImageForWrite(Dst, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                                                           VK_ACCESS_2_TRANSFER_WRITE_BIT, false);
    if (DstW % 4u != 0u || DstH % 4u != 0u) {
        const VkDeviceSize Bytes = VkDeviceSize(SrcW) * SrcH * Block;
        if (BlockCopyDetail::BlockStaging.Size < Bytes) {
            ::SplatPortEngine::Renderer::Vulkan::DestroyBuffer(BlockCopyDetail::BlockStaging);
            BlockCopyDetail::BlockStaging = ::SplatPortEngine::Renderer::Vulkan::CreateBuffer(
                std::max<VkDeviceSize>(Bytes, 1u << 16),
                VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                ::SplatPortEngine::Renderer::Vulkan::MemoryUse::DeviceLocal);
        }
        if (BlockCopyDetail::BlockStaging.Handle) {
            VkBufferImageCopy Out{};
            Out.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, SrcLevel, SrcLayer, 1};
            Out.imageExtent = {SrcW, SrcH, 1};
            vkCmdCopyImageToBuffer(CbCmd, Src.Handle, VK_IMAGE_LAYOUT_GENERAL, BlockCopyDetail::BlockStaging.Handle, 1,
                                   &Out);
            VkMemoryBarrier2 MemBar{};
            MemBar.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
            MemBar.srcStageMask = MemBar.dstStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
            MemBar.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
            MemBar.dstAccessMask = VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT;
            VkDependencyInfo Dep{};
            Dep.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
            Dep.memoryBarrierCount = 1;
            Dep.pMemoryBarriers = &MemBar;
            vkCmdPipelineBarrier2(CbCmd, &Dep);

            VkBufferImageCopy In{};
            In.bufferRowLength = SrcW * 4u;
            In.bufferImageHeight = SrcH * 4u;
            In.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, DstLevel, DstLayer, 1};
            In.imageExtent = {DstW, DstH, 1};
            vkCmdCopyBufferToImage(CbCmd, BlockCopyDetail::BlockStaging.Handle, Dst.Handle, VK_IMAGE_LAYOUT_GENERAL, 1,
                                   &In);
            ::SplatPortEngine::Renderer::Vulkan::NoteImageTransferWrite(Dst);
            return;
        }
    }
    VkImageCopy Region{};
    Region.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, SrcLevel, SrcLayer, 1};
    Region.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, DstLevel, DstLayer, 1};
    Region.extent = {SrcW, SrcH, 1};
    vkCmdCopyImage(CbCmd, Src.Handle, VK_IMAGE_LAYOUT_GENERAL, Dst.Handle, VK_IMAGE_LAYOUT_GENERAL, 1, &Region);
    ::SplatPortEngine::Renderer::Vulkan::NoteImageTransferWrite(Dst);
}

void CopyCompressedAliasSlices(TextureEntry& Entry, const std::vector<CompressedSliceCopy>& Copies, uint32_t W,
                               uint32_t H, uint32_t Block) {
    BlockCopyDetail::DirtySubresources.clear();
    BlockCopyDetail::Batch.clear();
    BlockCopyDetail::BatchSubresources.clear();
    for (const auto& Item : Copies) {
        FlushPendingColorClear(*Item.Cb);
        WatchAliasColorTarget(Entry, *Item.Cb);
        const uint32_t SubKey = (Item.Mip << 16u) | (Item.Slice & 0xFFFFu);
        const auto PrevIt = Entry.CopiedSources.find(Item.Cb->Id);
        const bool Dirty = BlockCopyDetail::HasSubresource(BlockCopyDetail::DirtySubresources, SubKey) ||
                           PrevIt == Entry.CopiedSources.end() || PrevIt->second != Item.Cb->Img.ContentGeneration;
        if (!Dirty) continue;

        BlockCopyDetail::DirtySubresources.push_back(SubKey);
        const uint32_t Mw = std::max(1u, W >> Item.Mip), Mh = std::max(1u, H >> Item.Mip);
        if (Item.BlockEnc && (Mw % 4u != 0u || Mh % 4u != 0u)) {
            BlockCopyDetail::FlushDirectBatch(Entry.Img);
            CopyBlockEncodedImage(Item.Cb->Img, 0u, 0u, Item.Cb->Width, Item.Cb->Height, Entry.Img, Item.Mip,
                                  Item.Slice, Mw, Mh, Block);
        } else {
            if (BlockCopyDetail::HasSubresource(BlockCopyDetail::BatchSubresources, SubKey)) {
                BlockCopyDetail::FlushDirectBatch(Entry.Img);
            }
            const VkExtent3D Ext = Item.BlockEnc
                                       ? VkExtent3D{Item.Cb->Width, Item.Cb->Height, 1u}
                                       : VkExtent3D{std::min(Item.Cb->Width, Mw), std::min(Item.Cb->Height, Mh), 1u};
            BlockCopyDetail::Batch.push_back({Item.Cb, Item.Mip, Item.Slice, Ext});
            BlockCopyDetail::BatchSubresources.push_back(SubKey);
        }
        Entry.CopiedSources[Item.Cb->Id] = Item.Cb->Img.ContentGeneration;
    }
    BlockCopyDetail::FlushDirectBatch(Entry.Img);
}

namespace BlockCopyDetail {

static bool TryComputeAliasDirtyRect(const ColorTarget& Cb, uint64_t PrevGen, uint32_t FullW, uint32_t FullH,
                                     VkRect2D& OutRect, bool& OutSkip) {
    const uint64_t CurGen = Cb.Img.ContentGeneration;
    if (CurGen <= PrevGen || (CurGen - PrevGen) > Cb.DirtyWrites.size()) return false;
    int32_t MinX = INT32_MAX, MinY = INT32_MAX, MaxX = 0, MaxY = 0;
    for (uint64_t G = PrevGen + 1u; G <= CurGen; ++G) {
        const auto& DW = Cb.DirtyWrites[G & (Cb.DirtyWrites.size() - 1u)];
        if (DW.Gen != G) return false;
        if (!DW.Rect.extent.width || !DW.Rect.extent.height) continue;
        MinX = std::min(MinX, DW.Rect.offset.x);
        MinY = std::min(MinY, DW.Rect.offset.y);
        MaxX = std::max(MaxX, DW.Rect.offset.x + int32_t(DW.Rect.extent.width));
        MaxY = std::max(MaxY, DW.Rect.offset.y + int32_t(DW.Rect.extent.height));
    }
    const int32_t X0 = std::max(0, MinX), Y0 = std::max(0, MinY);
    const int32_t X1 = std::min(int32_t(FullW), MaxX), Y1 = std::min(int32_t(FullH), MaxY);
    if (MinX == INT32_MAX || X1 <= X0 || Y1 <= Y0) {
        OutSkip = true;
        return true;
    }
    OutRect = {{X0, Y0}, {uint32_t(X1 - X0), uint32_t(Y1 - Y0)}};
    return true;
}

} // namespace BlockCopyDetail

void BuildColorAliasCopyRegion(const ColorTarget& Cb, const ::SplatPortEngine::Renderer::Vulkan::Image& Dst, uint32_t W,
                               uint32_t H, uint32_t Mip, uint32_t DstSlice, bool HasPrevGen, uint64_t PrevGen,
                               bool ForceFull, VkImageCopy& OutRegion, bool& OutSkipCopy) {
    OutSkipCopy = false;
    const uint32_t Mw = std::max(1u, W >> Mip), Mh = std::max(1u, H >> Mip);
    const uint32_t FullW = std::min(Cb.Width, Mw), FullH = std::min(Cb.Height, Mh);
    const bool Is3d = (Dst.Desc.Type == VK_IMAGE_TYPE_3D);
    OutRegion = {{VK_IMAGE_ASPECT_COLOR_BIT, 0u, 0u, 1u},
                 {0, 0, 0},
                 {VK_IMAGE_ASPECT_COLOR_BIT, Mip, Is3d ? 0u : DstSlice, 1u},
                 {0, 0, Is3d ? int32_t(DstSlice) : 0},
                 {FullW, FullH, 1u}};
    if (ForceFull || !HasPrevGen || Is3d || Cb.Img.Desc.Width != Cb.Width || Cb.Img.Desc.Height != Cb.Height) return;

    VkRect2D DirtyRect{};
    if (!BlockCopyDetail::TryComputeAliasDirtyRect(Cb, PrevGen, FullW, FullH, DirtyRect, OutSkipCopy) || OutSkipCopy)
        return;
    OutRegion.srcOffset = {DirtyRect.offset.x, DirtyRect.offset.y, 0};
    OutRegion.dstOffset = {DirtyRect.offset.x, DirtyRect.offset.y, 0};
    OutRegion.extent = {DirtyRect.extent.width, DirtyRect.extent.height, 1u};
}

void ShutdownAliasStaging() {
    ::SplatPortEngine::Renderer::Vulkan::DestroyBuffer(BlockCopyDetail::BlockStaging);
    BlockCopyDetail::BlockStaging = {};
    BlockCopyDetail::Batch = {};
    BlockCopyDetail::DirtySubresources = {};
    BlockCopyDetail::BatchSubresources = {};
    BlockCopyDetail::ReadImages = {};
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
