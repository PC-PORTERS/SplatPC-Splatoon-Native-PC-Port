#pragma once

#include "Backends/Vulkan/VkImages.hpp"

#include <cstdint>

namespace SplatPortEngine::Renderer::Vulkan {

void NotePrologueWrite();
void SyncPrologueIfDirty(VkPipelineStageFlags2 DstStage = VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT |
                                                          VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                         VkAccessFlags2 DstAccess = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);

void NoteImageWriteStage(Image& Img, VkPipelineStageFlags2 Stage, VkAccessFlags2 Access, bool BumpGeneration = true);
void UntrackImageHazards(Image& Img);

void SyncImagesForRead(Image* const* Images, size_t Count, VkPipelineStageFlags2 DstStage, VkAccessFlags2 DstAccess);
void SyncImageForRead(Image& Img, VkPipelineStageFlags2 DstStage, VkAccessFlags2 DstAccess);

void SyncImagesForWrite(Image* const* Images, size_t Count, VkPipelineStageFlags2 DstStage, VkAccessFlags2 DstAccess,
                        bool DiscardPrevious = false);
void SyncImageForWrite(Image& Img, VkPipelineStageFlags2 DstStage, VkAccessFlags2 DstAccess,
                       bool DiscardPrevious = false);

void FlushAllPendingImageHazards(VkPipelineStageFlags2 DstStage, VkAccessFlags2 DstAccess);

} // namespace SplatPortEngine::Renderer::Vulkan
