#include "Gx2/RenderApi.hpp"
#include "Gx2/Perf.hpp"
#include "Gx2/FrameInterp.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

::SplatPortEngine::Renderer::Vulkan::UploadSpan BuildAndUploadProgramUfBlock(uint8_t* Mem, Program& Prog,
                                                                             unsigned Stage, VkDeviceSize Align) {
    PerfScope Scope(PerfSlot::Uniform);
    auto& S = State();
    const auto& Info = Prog.Info[Stage];
    const auto& Vk = Info.Vk;
    const uint32_t BlockSize = std::max<uint32_t>(Vk.UniformBlockBytes, 16u);
    auto& Fast = Prog.UfFast[Stage];
    if (Fast.MemRemap < 0) {
        bool MemRead = false;
        if (Info.UniformMode == 1u) {
            for (const auto& E : Info.Remapped) {
                if (!E.IsRegister) {
                    MemRead = true;
                    break;
                }
            }
        }
        Fast.MemRemap = MemRead ? 1 : 0;
    }

    const auto FbScale = FramebufferCoordinateScale();
    const bool CanFast = Prog.TexScaleMask[Stage] == 0u && Fast.MemRemap == 0 && !FrameInterp::IsReplaying() &&
                         !FrameInterp::IsCapturing();
    if (CanFast && Fast.Size == BlockSize && Fast.UniformGen == S.UniformGeneration[Stage] &&
        Fast.RegGen == S.UfRegGeneration && Fast.PointSize == S.Raster.PointSize && Fast.FbScale == FbScale &&
        ::SplatPortEngine::Renderer::Vulkan::KeepUploadSpanAlive(Fast.Span)) {
        return Fast.Span;
    }

    auto& Block = Prog.UfBlockScratch[Stage];
    Block.assign(BlockSize, '\0');
    auto Put = [&](int32_t Offset, const void* Data, size_t Bytes) {
        if (Offset >= 0 && size_t(Offset) + Bytes <= Block.size()) std::memcpy(Block.data() + Offset, Data, Bytes);
    };
    if (Info.UniformMode == 1u && Vk.OffsetRemapped >= 0 &&
        size_t(Vk.OffsetRemapped) + Info.Remapped.size() * 16u <= Block.size()) {
        char* Values = Block.data() + Vk.OffsetRemapped;
        for (const auto& Entry : Info.Remapped) {
            if (Entry.MappedIndex >= Info.Remapped.size()) continue;
            char* Dst = Values + Entry.MappedIndex * 16u;
            if (Entry.IsRegister) {
                std::memcpy(Dst, S.UniformWords[Stage].data() + Entry.Index * 4u, 16);
            } else {
                const auto& Blk = S.UniformBlocks[Stage][Entry.Bank];
                const uint32_t Off = Entry.Index * 16u;
                if (Blk.Address && Off + 16u <= Blk.Size && MemoryAccessible(Mem, Blk.Address + Off, 16u)) {
                    std::memcpy(Dst, Mem + Blk.Address + Off, 16u);
                }
            }
        }
    } else if (Info.UniformMode == 2u && Vk.OffsetRegisters >= 0) {
        Put(Vk.OffsetRegisters, S.UniformWords[Stage].data(), size_t(std::min(Vk.RegisterVec4s, 256)) * 16u);
    }
    if (Vk.OffsetAlphaRef >= 0) {
        const uint32_t AlphaRef = S.Regs[0xA10Eu];
        Put(Vk.OffsetAlphaRef, &AlphaRef, 4u);
    }
    if (Vk.OffsetPointSize >= 0) Put(Vk.OffsetPointSize, &S.Raster.PointSize, 4);
    if (Vk.OffsetWindowToClip >= 0) {
        float Xs = 0.0f, Ys = 0.0f;
        std::memcpy(&Xs, &S.Regs[0xA10Fu], 4);
        std::memcpy(&Ys, &S.Regs[0xA111u], 4);
        const float T[2] = {Xs != 0.0f ? 1.0f / Xs : 0.0f, Ys != 0.0f ? -1.0f / Ys : 0.0f};
        Put(Vk.OffsetWindowToClip, T, 8);
    }
    if (Vk.OffsetFragCoordScale >= 0) {
        const float Fcs[4] = {1.0f / FbScale[0], 1.0f / FbScale[1], 0.0f, 0.0f};
        Put(Vk.OffsetFragCoordScale, Fcs, 16);
    }
    for (uint32_t M = Prog.TexScaleMask[Stage]; M != 0u; M &= M - 1u) {
        const unsigned T = static_cast<unsigned>(std::countr_zero(M));
        const uint8_t Dim = Vk.TextureDim[T];
        const unsigned Idx = (Dim == 1u) ? 4u : (Dim == 3u) ? 1u : (Dim == 5u) ? 2u : (Dim == 4u) ? 3u : 0u;
        const TexObject* Tex = (Dim == 0u) ? nullptr : S.Units[(Stage == 0 ? 32u : 0u) + T][Idx];
        const auto Scale = Tex ? Tex->CoordinateScale : std::array<float, 2>{1.0f, 1.0f};
        Put(Vk.OffsetTexScale[T], Scale.data(), 8);
    }

    if (FrameInterp::IsReplaying())
        FrameInterp::ReplayUniformWords(Stage, Block.data(), Block.size());
    else if (FrameInterp::IsCapturing())
        FrameInterp::RecordUniformWords(Stage, Block.data(), Block.size());

    const ::SplatPortEngine::Renderer::Vulkan::UploadSpan Span =
        UploadProgramUfBlock(Prog, Stage, Block, BlockSize, Align);
    if (!Span.Data) return {};
    if (CanFast) {
        Fast.UniformGen = S.UniformGeneration[Stage];
        Fast.RegGen = S.UfRegGeneration;
        Fast.PointSize = S.Raster.PointSize;
        Fast.FbScale = FbScale;
        Fast.Span = Span;
        Fast.Size = BlockSize;
    }
    return Span;
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
