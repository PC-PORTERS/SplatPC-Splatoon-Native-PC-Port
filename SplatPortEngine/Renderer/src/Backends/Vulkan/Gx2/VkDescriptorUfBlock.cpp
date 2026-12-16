#include "Gx2/RenderApi.hpp"
#include "Gx2/Perf.hpp"
#include "Gx2/FrameInterp.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Utils.hpp"
#include "Backends/Vulkan/VkBufferSlab.hpp"
#include "Backends/Vulkan/VkSync.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

::SplatPortEngine::Renderer::Vulkan::UploadSpan UploadProgramUfBlock(Program& Prog, unsigned Stage, std::string& Block,
                                                                     VkDeviceSize BlockSize, VkDeviceSize Align) {
    namespace Vk = ::SplatPortEngine::Renderer::Vulkan;
    const uint64_t Serial = Vk::GetRecordingSerial();
    const uint64_t Hash = Utils::HashBytes(Block.data(), BlockSize);
    auto& Slots = Prog.UfBlockSlots[Stage];
    int HitSlot = -1;
    const uint8_t MruIdx = Prog.UfBlockMru[Stage];
    if (Slots[MruIdx].Hash == Hash && Slots[MruIdx].Bytes == Block) {
        HitSlot = int(MruIdx);
    } else {
        for (unsigned I = 0; I < Slots.size(); ++I) {
            if (I != MruIdx && Slots[I].Hash == Hash && Slots[I].Bytes == Block) {
                HitSlot = int(I);
                Prog.UfBlockMru[Stage] = uint8_t(I);
                break;
            }
        }
    }
    if (HitSlot >= 0) {
        auto& Slot = Slots[size_t(HitSlot)];
        if (Slot.Slab) {
            Slot.ReservedSerial = Serial;
            return {Slot.Slab.Buffer, Slot.Slab.Offset, BlockSize, nullptr, UINT64_MAX};
        }
        const bool Alive = Slot.ReservedSerial == Serial || Vk::KeepUploadSpanAlive(Slot.Span);
        if (!Alive || Slot.StableHits >= 16u) {
            Slot.Slab = Vk::AllocateBufferSlab(Slot.Bytes.data(), BlockSize, BlockSize, Align);
            if (Slot.Slab) {
                Slot.ReservedSerial = Serial;
                Slot.Span = {Slot.Slab.Buffer, Slot.Slab.Offset, BlockSize, nullptr, UINT64_MAX};
                return Slot.Span;
            }
        }
        if (Alive) {
            ++Slot.StableHits;
            Slot.ReservedSerial = Serial;
            return Slot.Span;
        }
        Slot.Span = Vk::AllocateUpload(BlockSize, Align);
        if (!Slot.Span.Data) return {};
        std::memcpy(Slot.Span.Data, Slot.Bytes.data(), BlockSize);
        Slot.ReservedSerial = Serial;
        return Slot.Span;
    }

    ++Counters().UniformUploads;
    const uint8_t DstIdx = Prog.UfBlockNext[Stage];
    Prog.UfBlockNext[Stage] = uint8_t((DstIdx + 1u) & 3u);
    Prog.UfBlockMru[Stage] = DstIdx;
    auto& Slot = Slots[DstIdx];
    if (Slot.Slab) {
        Vk::FreeBufferSlab(Slot.Slab, Slot.ReservedSerial);
        Prog.UfFast[Stage].Size = 0u;
    }
    Slot.StableHits = 0u;
    Slot.Span = Vk::AllocateUpload(BlockSize, Align);
    if (!Slot.Span.Data) return {};
    std::memcpy(Slot.Span.Data, Block.data(), BlockSize);
    Slot.Hash = Hash;
    Slot.Bytes.swap(Block);
    Slot.ReservedSerial = Serial;
    return Slot.Span;
}

::SplatPortEngine::Renderer::Vulkan::UploadSpan BuildAndUploadProgramUfBlock(uint8_t* Mem, Program& Prog,
                                                                             unsigned Stage, VkDeviceSize Align) {
    Renderer::Gx2::PerfScope Scope(Renderer::Gx2::PerfSlot::Uniform);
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

    const std::array<float, 2> FbScale =
        (Vk.OffsetFragCoordScale >= 0) ? FramebufferCoordinateScale() : std::array<float, 2>{1.0f, 1.0f};
    const uint64_t GenWant = (Fast.MemRemap == 0) ? S.UniformRegGen[Stage] : S.UniformGeneration[Stage];
    const bool CanFast = Prog.TexScaleMask[Stage] == 0u && Fast.MemRemap == 0 &&
                         !Renderer::Gx2::FrameInterp::IsReplaying() && !Renderer::Gx2::FrameInterp::IsCapturing();
    if (CanFast && Fast.Size == BlockSize && Fast.UniformGen == GenWant && Fast.RegGen == S.UfRegGeneration &&
        Fast.PointSize == S.Raster.PointSize && Fast.FbScale == FbScale &&
        (Fast.Span.ChunkId == UINT64_MAX || ::SplatPortEngine::Renderer::Vulkan::KeepUploadSpanAlive(Fast.Span))) {
        return Fast.Span;
    }

    auto& Block = Prog.UfBlockScratch[Stage];
    Block.assign(BlockSize, '\0');
    auto Put = [&](int32_t Offset, const void* Data, size_t Bytes) {
        if (Offset >= 0 && size_t(Offset) + Bytes <= Block.size()) std::memcpy(Block.data() + Offset, Data, Bytes);
    };
    if (Info.UniformMode == 1u && Vk.OffsetRemapped >= 0 &&
        size_t(Vk.OffsetRemapped) + Info.Remapped.size() * 16u <= Block.size()) {
        uint16_t CheckedBanks = 0u, ValidBanks = 0u;
        char* Values = Block.data() + Vk.OffsetRemapped;
        for (const auto& Entry : Info.Remapped) {
            if (Entry.MappedIndex >= Info.Remapped.size()) continue;
            char* Dst = Values + Entry.MappedIndex * 16u;
            if (Entry.IsRegister) {
                std::memcpy(Dst, S.UniformWords[Stage].data() + Entry.Index * 4u, 16);
            } else {
                const uint16_t Bit = uint16_t(1u << Entry.Bank);
                const auto& Blk = S.UniformBlocks[Stage][Entry.Bank];
                if (!(CheckedBanks & Bit)) {
                    CheckedBanks |= Bit;
                    if (Blk.Address && Blk.Size && MemoryAccessible(Mem, Blk.Address, Blk.Size)) ValidBanks |= Bit;
                }
                const uint32_t Off = Entry.Index * 16u;
                if ((ValidBanks & Bit) && Off + 16u <= Blk.Size) std::memcpy(Dst, Mem + Blk.Address + Off, 16u);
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

    if (Renderer::Gx2::FrameInterp::IsReplaying())
        Renderer::Gx2::FrameInterp::ReplayUniformWords(Stage, Block.data(), Block.size());
    else if (Renderer::Gx2::FrameInterp::IsCapturing())
        Renderer::Gx2::FrameInterp::RecordUniformWords(Stage, Block.data(), Block.size());

    const ::SplatPortEngine::Renderer::Vulkan::UploadSpan Span =
        UploadProgramUfBlock(Prog, Stage, Block, BlockSize, Align);
    if (!Span.BufferHandle) return {};
    if (CanFast) {
        Fast.UniformGen = GenWant;
        Fast.RegGen = S.UfRegGeneration;
        Fast.PointSize = S.Raster.PointSize;
        Fast.FbScale = FbScale;
        Fast.Span = Span;
        Fast.Size = BlockSize;
    }
    return Span;
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
