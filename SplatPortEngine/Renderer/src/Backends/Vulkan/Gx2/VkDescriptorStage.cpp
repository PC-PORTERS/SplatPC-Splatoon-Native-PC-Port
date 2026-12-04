#include "Gx2/RenderApi.hpp"
#include "Gx2/FrameInterp.hpp"
#include "Gx2/Perf.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/Gx2/VkStageDescriptorCache.hpp"
#include "Backends/Vulkan/VkDebugDiag.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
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
    return (H ^ (V + 0x9E3779B97F4A7C15ull + (H << 6) + (H >> 2))) * 0xBF58476D1CE4E5B9ull;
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
    const bool InterpActive = FrameInterp::IsReplaying() || FrameInterp::IsCapturing();
    const auto& CapsLimits = ::SplatPortEngine::Renderer::Vulkan::GetCaps().Limits;
    const VkDeviceSize Align = std::max<VkDeviceSize>(CapsLimits.minUniformBufferOffsetAlignment, 16);
    const VkDeviceSize MaxUboRange = CapsLimits.maxUniformBufferRange;
    uint64_t Hash = uint64_t(Prog.Id) ^ (uint64_t(Stage) << 32);

    if (Vk.UniformVarsBinding >= 0) {
        const uint32_t BlockSize = std::max<uint32_t>(Vk.UniformBlockBytes, 16u);
        const ::SplatPortEngine::Renderer::Vulkan::UploadSpan Span =
            BuildAndUploadProgramUfBlock(Mem, Prog, Stage, Align);
        if (!Span.BufferHandle) return false;
        AppendStageBufferWrite(D, Span.BufferHandle, Span.Offset, BlockSize, uint32_t(Vk.UniformVarsBinding));
        Hash = DescriptorDetail::MixHash64(Hash, reinterpret_cast<uintptr_t>(Span.BufferHandle));
        Hash =
            DescriptorDetail::MixHash64(Hash, (Span.Offset << 16) ^ (BlockSize << 5) ^ uint32_t(Vk.UniformVarsBinding));
    }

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
            if (!InterpActive && TryResolveGpuStreamoutBuffer(Mem, Blk.Address, Blk.Size, GpuUboBuf, GpuUboOff)) {
                Span = {GpuUboBuf, GpuUboOff, Bytes, nullptr, UINT64_MAX};
                S.UboBindingPoints[GlBind] = Span;
            } else {
                if (HasPendingStreamouts()) FlushStreamoutsIfOverlaps(Mem, Blk.Address, Blk.Size);
                const uint8_t* Src = nullptr;
                if (FrameInterp::IsReplaying())
                    Src = FrameInterp::ReplayUniformBank(Stage, Bank, Blk.Size);
                else if (FrameInterp::IsCapturing())
                    FrameInterp::RecordUniformBank(Stage, Bank, Mem + Blk.Address, Blk.Size);
                Span = UploadGuestUniformBlock(Mem, Blk.Address, Blk.Size, Bytes, Align, Src);
                if (!Span.BufferHandle) return false;
                S.UboBindingPoints[GlBind] = Span;
            }
        } else if (GlBind >= 0 && GlBind < 48 &&
                   ::SplatPortEngine::Renderer::Vulkan::KeepUploadSpanAlive(S.UboBindingPoints[GlBind])) {
            Span = S.UboBindingPoints[GlBind];
        } else {
            const char* Reason = (GlBind < 0 || GlBind >= 48)  ? "bad_bind"
                                 : (!Blk.Address || !Blk.Size) ? "empty_blk"
                                                               : "bad_mem";
            ::SplatPortEngine::Renderer::Vulkan::DebugDiag::NoteZeroUbo(Prog.Id, Stage, Bank, Blk.Address, Blk.Size,
                                                                        Reason);
            Span = DescriptorDetail::GetZeroUbo();
        }
        if (!Span.BufferHandle) return false;
        const VkDeviceSize Range = std::min<VkDeviceSize>(std::max<VkDeviceSize>(Span.Size, 16u), MaxUboRange);
        const uint32_t DstBind = uint32_t(Vk.UniformBufferBindings[Bank]);
        AppendStageBufferWrite(D, Span.BufferHandle, Span.Offset, Range, DstBind);
        Hash = DescriptorDetail::MixHash64(Hash, reinterpret_cast<uintptr_t>(Span.BufferHandle));
        Hash = DescriptorDetail::MixHash64(Hash, (Span.Offset << 16) ^ (Range << 5) ^ DstBind);
    }

    OutUboHash = Hash | 1ull;
    return true;
}

bool StageBuildUniformsAndTextures(uint8_t* Mem, Program& Prog, unsigned Stage, StageDescriptors& D) {
    PerfScope Scope(PerfSlot::Stage);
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
