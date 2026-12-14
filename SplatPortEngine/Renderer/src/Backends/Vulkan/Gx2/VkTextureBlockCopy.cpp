#include "Backends/Vulkan/Gx2/VkTextureBlockCopy.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkHazardTracker.hpp"
#include "Backends/Vulkan/VkImages.hpp"
#include "Backends/Vulkan/VkMemory.hpp"
#include "Backends/Vulkan/VkSync.hpp"

#include <algorithm>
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

void ShutdownAliasStaging() {
    ::SplatPortEngine::Renderer::Vulkan::DestroyBuffer(BlockCopyDetail::BlockStaging);
    BlockCopyDetail::BlockStaging = {};
    BlockCopyDetail::Batch = {};
    BlockCopyDetail::DirtySubresources = {};
    BlockCopyDetail::BatchSubresources = {};
    BlockCopyDetail::ReadImages = {};
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
