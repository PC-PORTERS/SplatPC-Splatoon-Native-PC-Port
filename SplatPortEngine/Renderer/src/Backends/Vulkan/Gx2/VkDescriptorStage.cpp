#include "Gx2/RenderApi.hpp"
#include "Gx2/FrameInterp.hpp"
#include "Gx2/Perf.hpp"
#include "Gx2/WriteWatch.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/Gx2/VkStageDescriptorCache.hpp"
#include "Backends/Vulkan/VkDebugDiag.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkImages.hpp"
#include "Backends/Vulkan/VkMemory.hpp"
#include "Backends/Vulkan/VkSync.hpp"

#include <bit>
#include <cstring>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

void BuildStageTextures(uint8_t* Mem, RenderState& S, Program& Prog, unsigned Stage, StageDescriptors& D,
                        uint64_t& OutTexBuildId, uint64_t& OutTexWriteHash);

namespace DescriptorDetail {
::SplatPortEngine::Renderer::Vulkan::Buffer ZeroUboBuf{};

static ::SplatPortEngine::Renderer::Vulkan::UploadSpan GetZeroUbo() {
    namespace Vk = ::SplatPortEngine::Renderer::Vulkan;
    if (!ZeroUboBuf.Handle) {
        ZeroUboBuf = Vk::CreateBuffer(65536u, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, Vk::MemoryUse::Upload);
        if (ZeroUboBuf.Handle && ZeroUboBuf.Memory.Mapped) {
            std::memset(ZeroUboBuf.Memory.Mapped, 0, 65536u);
            Vk::FlushMappedMemory(ZeroUboBuf.Memory, 0u, 65536u);
        }
    }
    return {ZeroUboBuf.Handle, 0u, ZeroUboBuf.Size, ZeroUboBuf.Memory.Mapped, 0u};
}

inline uint64_t MixHash64(uint64_t H, uint64_t V) {
    return Utils::HashCombine64(H, V) * 0xBF58476D1CE4E5B9ull;
}
} // namespace DescriptorDetail

void ResetZeroUboCache() {
    ::SplatPortEngine::Renderer::Vulkan::DestroyBuffer(DescriptorDetail::ZeroUboBuf);
    ResetUniformSpanCache();
}

static bool BuildStageUniforms(uint8_t* Mem, RenderState& S, Program& Prog, unsigned Stage, StageDescriptors& D,
                               uint64_t& OutUboHash) {
    const auto& Info = Prog.Info[Stage];
    const auto& Vk = Info.Vk;
    const bool InterpActive = Renderer::Gx2::FrameInterp::IsReplaying() || Renderer::Gx2::FrameInterp::IsCapturing();
    const bool PendingSo = HasPendingStreamouts();
    const bool GpuSo = HasGpuStreamouts();
    const uint64_t Serial = ::SplatPortEngine::Renderer::Vulkan::GetRecordingSerial();
    const bool NeedBanks = (Prog.LiveBanks[Stage] != 0u);
    const bool NeedUfVars = (Vk.UniformVarsBinding >= 0);
    const bool NeedTexScale = NeedUfVars && (Prog.TexScaleMask[Stage] != 0u);
    const uint64_t BatchId = NeedBanks ? ::SplatPortEngine::Renderer::Gx2::WriteWatchBatchId() : 0u;
    const uint64_t WriteSeq = NeedBanks ? ::SplatPortEngine::Renderer::Gx2::GuestWriteSequence() : 0u;

    auto& Cache = Prog.StageUniformCache[Stage];
    if (Cache.Valid && Cache.Mem == Mem && Cache.Serial == Serial && !PendingSo && !GpuSo && !InterpActive) {
        const bool BanksOk =
            !NeedBanks ||
            (BatchId != 0u && BatchId == Cache.BatchId && WriteSeq == Cache.GuestWriteSeq &&
             S.UniformGeneration[Stage] == Cache.BankUniformGen && S.UboInvalidationGen == Cache.UboInvGen);
        bool UfOk = true;
        if (BanksOk && NeedUfVars) {
            if (Prog.UfFast[Stage].MemRemap < 0) {
                UfOk = false;
            } else {
                const uint64_t GenWant =
                    (Prog.UfFast[Stage].MemRemap == 0) ? S.UniformRegGen[Stage] : S.UniformGeneration[Stage];
                UfOk =
                    (GenWant == Cache.UfGenWant && S.UfRegGeneration == Cache.UfRegGen &&
                     (Vk.OffsetPointSize < 0 || S.Raster.PointSize == Cache.PointSize) &&
                     (Vk.OffsetFragCoordScale < 0 || FramebufferCoordinateScale() == Cache.FbScale) &&
                     (!NeedTexScale ||
                      (S.TextureGen[Stage] == Cache.TexGen && !S.HasPendingTargetClears &&
                       S.EffectiveColorRevision() == Cache.ColorRev && S.EffectiveDepthRevision() == Cache.DepthRev &&
                       ::SplatPortEngine::Renderer::Vulkan::GetImageWriteGeneration() == Cache.ImgWriteGen)));
            }
        }
        if (BanksOk && UfOk) {
            for (uint32_t I = 0u; I < Cache.Count; ++I) {
                const auto& B = Cache.Buffers[I];
                AppendStageBufferWrite(D, B.Handle, B.Offset, B.Range, B.Binding);
            }
            OutUboHash = Cache.UboHash;
            return true;
        }
    }

    const uint32_t BaseBuf = D.BufferCount;
    const auto& CapsLimits = ::SplatPortEngine::Renderer::Vulkan::GetCaps().Limits;
    const VkDeviceSize Align = std::max<VkDeviceSize>(CapsLimits.minUniformBufferOffsetAlignment, 16);
    const VkDeviceSize MaxUboRange = CapsLimits.maxUniformBufferRange;
    uint64_t Hash = uint64_t(Prog.Id) ^ (uint64_t(Stage) << 32);

    if (NeedUfVars) {
        const uint32_t BlockSize = std::max<uint32_t>(Vk.UniformBlockBytes, 16u);
        const ::SplatPortEngine::Renderer::Vulkan::UploadSpan Span =
            BuildAndUploadProgramUfBlock(Mem, Prog, Stage, Align);
        if (!Span.BufferHandle) return false;
        AppendStageBufferWrite(D, Span.BufferHandle, Span.Offset, BlockSize, uint32_t(Vk.UniformVarsBinding));
        Hash = DescriptorDetail::MixHash64(Hash, reinterpret_cast<uintptr_t>(Span.BufferHandle));
        Hash =
            DescriptorDetail::MixHash64(Hash, (Span.Offset << 16) ^ (BlockSize << 5) ^ uint32_t(Vk.UniformVarsBinding));
    }

    bool UsedFallback = false;
    for (uint32_t M = Prog.LiveBanks[Stage]; M != 0u; M &= M - 1u) {
        const unsigned Bank = static_cast<unsigned>(std::countr_zero(M));
        const int GlBind = Info.BufferBindings[Bank];
        auto& Blk = S.UniformBlocks[Stage][Bank];
        ::SplatPortEngine::Renderer::Vulkan::UploadSpan Span{};
        if (GlBind >= 0 && GlBind < 48 && Blk.Address && Blk.Size && MemoryAccessible(Mem, Blk.Address, Blk.Size)) {
            const VkDeviceSize Declared = VkDeviceSize(Vk.UniformBufferVec4s[Bank]) * 16u;
            const VkDeviceSize Bytes = std::max<VkDeviceSize>(std::max<VkDeviceSize>(Blk.Size, Declared), 16u);
            VkBuffer GpuUboBuf = VK_NULL_HANDLE;
            VkDeviceSize GpuUboOff = 0u;
            if (!InterpActive && GpuSo &&
                TryResolveGpuStreamoutBuffer(Mem, Blk.Address, Blk.Size, GpuUboBuf, GpuUboOff)) {
                Span = {GpuUboBuf, GpuUboOff, Bytes, nullptr, UINT64_MAX};
                S.UboBindingPoints[GlBind] = Span;
                UsedFallback = true;
            } else {
                if (PendingSo) FlushStreamoutsIfOverlaps(Mem, Blk.Address, Blk.Size);
                const uint8_t* Src = nullptr;
                if (Renderer::Gx2::FrameInterp::IsReplaying())
                    Src = Renderer::Gx2::FrameInterp::ReplayUniformBank(Stage, Bank, Blk.Size);
                else if (Renderer::Gx2::FrameInterp::IsCapturing())
                    Renderer::Gx2::FrameInterp::RecordUniformBank(Stage, Bank, Mem + Blk.Address, Blk.Size);
                Span = UploadGuestUniformBlock(Mem, Blk.Address, Blk.Size, Bytes, Align, Src);
                if (!Span.BufferHandle) return false;
                S.UboBindingPoints[GlBind] = Span;
            }
        } else if (GlBind >= 0 && GlBind < 48 &&
                   ::SplatPortEngine::Renderer::Vulkan::KeepUploadSpanAlive(S.UboBindingPoints[GlBind])) {
            Span = S.UboBindingPoints[GlBind];
            UsedFallback = true;
        } else {
            const char* Reason = (GlBind < 0 || GlBind >= 48)  ? "bad_bind"
                                 : (!Blk.Address || !Blk.Size) ? "empty_blk"
                                                               : "bad_mem";
            ::SplatPortEngine::Renderer::Vulkan::DebugDiag::NoteZeroUbo(Prog.Id, Stage, Bank, Blk.Address, Blk.Size,
                                                                        Reason);
            Span = DescriptorDetail::GetZeroUbo();
            UsedFallback = true;
        }
        if (!Span.BufferHandle) return false;
        const VkDeviceSize Range = std::min<VkDeviceSize>(std::max<VkDeviceSize>(Span.Size, 16u), MaxUboRange);
        const uint32_t DstBind = uint32_t(Vk.UniformBufferBindings[Bank]);
        AppendStageBufferWrite(D, Span.BufferHandle, Span.Offset, Range, DstBind);
        Hash = DescriptorDetail::MixHash64(Hash, reinterpret_cast<uintptr_t>(Span.BufferHandle));
        Hash = DescriptorDetail::MixHash64(Hash, (Span.Offset << 16) ^ (Range << 5) ^ DstBind);
    }

    OutUboHash = Hash | 1ull;
    const uint32_t WrittenBufs = D.BufferCount - BaseBuf;
    if (!UsedFallback && !PendingSo && !GpuSo && !InterpActive && (!NeedBanks || BatchId != 0u) &&
        (!NeedUfVars || Prog.UfFast[Stage].MemRemap >= 0) && WrittenBufs <= Cache.Buffers.size()) {
        Cache.Valid = true;
        Cache.Mem = Mem;
        Cache.Serial = Serial;
        Cache.BatchId = BatchId;
        Cache.GuestWriteSeq = WriteSeq;
        Cache.BankUniformGen = S.UniformGeneration[Stage];
        Cache.UboInvGen = S.UboInvalidationGen;
        Cache.UfGenWant =
            NeedUfVars ? ((Prog.UfFast[Stage].MemRemap == 0) ? S.UniformRegGen[Stage] : S.UniformGeneration[Stage])
                       : 0u;
        Cache.UfRegGen = S.UfRegGeneration;
        Cache.TexGen = S.TextureGen[Stage];
        Cache.ColorRev = NeedTexScale ? S.EffectiveColorRevision() : 0u;
        Cache.DepthRev = NeedTexScale ? S.EffectiveDepthRevision() : 0u;
        Cache.ImgWriteGen = NeedTexScale ? ::SplatPortEngine::Renderer::Vulkan::GetImageWriteGeneration() : 0u;
        Cache.PointSize = S.Raster.PointSize;
        Cache.FbScale = (NeedUfVars && Vk.OffsetFragCoordScale >= 0) ? FramebufferCoordinateScale()
                                                                     : std::array<float, 2>{1.0f, 1.0f};
        Cache.UboHash = OutUboHash;
        Cache.Count = WrittenBufs;
        for (uint32_t I = 0u; I < WrittenBufs; ++I) {
            const uint32_t WIdx = D.WriteCount - WrittenBufs + I;
            const auto& Buf = D.Buffers[BaseBuf + I];
            Cache.Buffers[I] = {Buf.buffer, Buf.offset, Buf.range, D.Writes[WIdx].dstBinding};
        }
    } else {
        Cache.Valid = false;
    }
    return true;
}

bool StageBuildUniformsAndTextures(uint8_t* Mem, Program& Prog, unsigned Stage, StageDescriptors& D) {
    Renderer::Gx2::PerfScope Scope(Renderer::Gx2::PerfSlot::Stage);
    auto& S = State();
    if (Stage == 0) {
        D.WriteCount = D.BufferCount = D.ImageCount = D.ReadImageCount = 0;
        D.StageBuildId = {0, 0};
        D.TexBuildId = {0, 0};
    }
    uint64_t UboHash = 0u, TexBuildId = 0u, TexWriteHash = 0u;
    if (!BuildStageUniforms(Mem, S, Prog, Stage, D, UboHash)) return false;
    BuildStageTextures(Mem, S, Prog, Stage, D, TexBuildId, TexWriteHash);
    D.TexBuildId[Stage] = TexBuildId;
    D.StageBuildId[Stage] = (DescriptorDetail::MixHash64(UboHash, TexWriteHash)) | 1ull;
    return true;
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
