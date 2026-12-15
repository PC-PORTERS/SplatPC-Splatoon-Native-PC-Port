#include "Backends/Vulkan/VkHazardTracker.hpp"
#include "Backends/Vulkan/VkInternal.hpp"

#include <algorithm>

namespace SplatPortEngine::Renderer::Vulkan {

namespace VkHazardTrackerDetail {

void ErasePendingWriteImage(Detail::SyncState& S, Image& Img) {
    if (!Img.InPendingWriteList) return;
    auto& List = S.PendingWriteImages;
    for (size_t I = 0; I < List.size(); ++I) {
        if (List[I] == &Img) {
            List[I] = List.back();
            List.pop_back();
            break;
        }
    }
    Img.InPendingWriteList = false;
}

void EmitMemoryBarrier(VkPipelineStageFlags2 SrcStage, VkAccessFlags2 SrcAccess, VkPipelineStageFlags2 DstStage,
                       VkAccessFlags2 DstAccess) {
    auto& S = Detail::GetSyncState();
    LeaveActiveRendering();
    if (S.PrologueDirty) {
        SrcStage |= VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
        SrcAccess |= VK_ACCESS_2_TRANSFER_WRITE_BIT;
        DstStage |= VK_PIPELINE_STAGE_2_VERTEX_INPUT_BIT | VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT;
        DstAccess |= VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_2_INDEX_READ_BIT | VK_ACCESS_2_UNIFORM_READ_BIT |
                     VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
        S.PrologueDirty = false;
    }
    VkMemoryBarrier2 Barrier{};
    Barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
    Barrier.srcStageMask = SrcStage ? SrcStage : VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT;
    Barrier.srcAccessMask = SrcAccess;
    Barrier.dstStageMask = DstStage;
    Barrier.dstAccessMask = DstAccess;
    VkDependencyInfo Dep{};
    Dep.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    Dep.memoryBarrierCount = 1u;
    Dep.pMemoryBarriers = &Barrier;
    vkCmdPipelineBarrier2(GetCommandBuffer(), &Dep);
    ++S.Barriers;
}

} // namespace VkHazardTrackerDetail

using namespace VkHazardTrackerDetail;

void NotePrologueWrite() {
    Detail::GetSyncState().PrologueDirty = true;
}

void SyncPrologueIfDirty(VkPipelineStageFlags2 DstStage, VkAccessFlags2 DstAccess) {
    auto& S = Detail::GetSyncState();
    if (!S.PrologueDirty) return;
    EmitMemoryBarrier(VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, DstStage, DstAccess);
}

void NoteImageWriteStage(Image& Img, VkPipelineStageFlags2 Stage, VkAccessFlags2 Access, bool BumpGeneration) {
    if (!Img.Handle) return;
    if (BumpGeneration) ++Img.ContentGeneration;
    Img.PendingWriteStage |= Stage;
    Img.PendingWriteAccess |= Access;
    Img.SyncedReadStages = 0u;
    Img.SyncedReadAccess = 0u;
    Img.UnsyncedReadStages = 0u;
    if (!Img.InPendingWriteList) {
        auto& S = Detail::GetSyncState();
        Img.InPendingWriteList = true;
        S.PendingWriteImages.push_back(&Img);
    }
}

void UntrackImageHazards(Image& Img) {
    ErasePendingWriteImage(Detail::GetSyncState(), Img);
    Img.PendingWriteStage = 0u;
    Img.PendingWriteAccess = 0u;
    Img.SyncedReadStages = 0u;
    Img.SyncedReadAccess = 0u;
    Img.UnsyncedReadStages = 0u;
}

void SyncImagesForRead(Image* const* Images, size_t Count, VkPipelineStageFlags2 DstStage, VkAccessFlags2 DstAccess) {
    auto& S = Detail::GetSyncState();
    VkPipelineStageFlags2 SrcStage = 0u;
    VkAccessFlags2 SrcAccess = 0u;
    bool Need = false;

    for (size_t I = 0; I < Count; ++I) {
        Image* Img = Images[I];
        if (!Img || !Img->Handle) continue;
        if (Img->PendingWriteStage != 0u &&
            ((Img->SyncedReadStages & DstStage) != DstStage || (Img->SyncedReadAccess & DstAccess) != DstAccess)) {
            SrcStage |= Img->PendingWriteStage;
            SrcAccess |= Img->PendingWriteAccess;
            Img->SyncedReadStages |= DstStage;
            Img->SyncedReadAccess |= DstAccess;
            Need = true;
        }
        Img->UnsyncedReadStages |= DstStage;
    }

    if (S.Dirty && ((SrcStage == 0u && S.DirtyStage != 0u) || Need)) {
        SrcStage |= S.DirtyStage;
        SrcAccess |= S.DirtyAccess;
        S.Dirty = false;
        S.DirtyStage = 0u;
        S.DirtyAccess = 0u;
        Need = true;
    }

    if (Need) {
        EmitMemoryBarrier(SrcStage, SrcAccess, DstStage, DstAccess);
    } else {
        SyncPrologueIfDirty(DstStage, DstAccess);
    }
}

void SyncImageForRead(Image& Img, VkPipelineStageFlags2 DstStage, VkAccessFlags2 DstAccess) {
    Image* Ptr = &Img;
    SyncImagesForRead(&Ptr, 1u, DstStage, DstAccess);
}

void SyncImagesForWrite(Image* const* Images, size_t Count, VkPipelineStageFlags2 DstStage, VkAccessFlags2 DstAccess,
                        bool DiscardPrevious) {
    auto& S = Detail::GetSyncState();
    VkPipelineStageFlags2 SrcStage = 0u;
    VkAccessFlags2 SrcAccess = 0u;
    bool Need = false;

    for (size_t I = 0; I < Count; ++I) {
        Image* Img = Images[I];
        if (!Img || !Img->Handle) continue;
        if (Img->PendingWriteStage != 0u) {
            SrcStage |= Img->PendingWriteStage;
            if (!DiscardPrevious) SrcAccess |= Img->PendingWriteAccess;
            Img->PendingWriteStage = 0u;
            Img->PendingWriteAccess = 0u;
            ErasePendingWriteImage(S, *Img);
            Need = true;
        }
        if (Img->UnsyncedReadStages != 0u) {
            SrcStage |= Img->UnsyncedReadStages;
            Img->UnsyncedReadStages = 0u;
            Need = true;
        }
        Img->SyncedReadStages = 0u;
        Img->SyncedReadAccess = 0u;
    }

    if (S.Dirty && S.DirtyStage != 0u) {
        SrcStage |= S.DirtyStage;
        SrcAccess |= S.DirtyAccess;
        S.Dirty = false;
        S.DirtyStage = 0u;
        S.DirtyAccess = 0u;
        Need = true;
    }

    if (Need) {
        EmitMemoryBarrier(SrcStage, SrcAccess, DstStage, DstAccess);
    } else {
        SyncPrologueIfDirty(DstStage, DstAccess);
    }
}

void SyncImageForWrite(Image& Img, VkPipelineStageFlags2 DstStage, VkAccessFlags2 DstAccess, bool DiscardPrevious) {
    Image* Ptr = &Img;
    SyncImagesForWrite(&Ptr, 1u, DstStage, DstAccess, DiscardPrevious);
}

void FlushAllPendingImageHazards(VkPipelineStageFlags2 DstStage, VkAccessFlags2 DstAccess) {
    auto& S = Detail::GetSyncState();
    if (S.PendingWriteImages.empty()) {
        SyncPrologueIfDirty(DstStage, DstAccess);
        return;
    }
    VkPipelineStageFlags2 SrcStage = 0u;
    VkAccessFlags2 SrcAccess = 0u;
    for (Image* Img : S.PendingWriteImages) {
        if (!Img) continue;
        SrcStage |= Img->PendingWriteStage;
        SrcAccess |= Img->PendingWriteAccess;
        Img->SyncedReadStages |= DstStage;
        Img->SyncedReadAccess |= DstAccess;
        if ((DstAccess & VK_ACCESS_2_MEMORY_WRITE_BIT) != 0u) {
            Img->PendingWriteStage = 0u;
            Img->PendingWriteAccess = 0u;
            Img->InPendingWriteList = false;
        }
    }
    if ((DstAccess & VK_ACCESS_2_MEMORY_WRITE_BIT) != 0u) {
        S.PendingWriteImages.clear();
    }
    if (S.Dirty) {
        SrcStage |= S.DirtyStage;
        SrcAccess |= S.DirtyAccess;
        S.Dirty = false;
        S.DirtyStage = 0u;
        S.DirtyAccess = 0u;
    }
    if (SrcStage != 0u) {
        EmitMemoryBarrier(SrcStage, SrcAccess, DstStage, DstAccess);
    } else {
        SyncPrologueIfDirty(DstStage, DstAccess);
    }
}

} // namespace SplatPortEngine::Renderer::Vulkan
