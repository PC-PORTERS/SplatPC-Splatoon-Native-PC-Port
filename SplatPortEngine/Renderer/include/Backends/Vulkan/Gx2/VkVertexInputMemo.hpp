#pragma once

#include "Gx2/WriteWatch.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/VkMemory.hpp"

#include <array>
#include <cstdint>
#include <cstring>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

struct VertexAttrInput {
    uint32_t Location;
    VkFormat Format;
    uint32_t Stride;
    uint32_t Rate;
    uint32_t Divisor;
};

struct FastInputMemo {
    uint32_t ProgId{0};
    const uint8_t* Mem{nullptr};
    uint64_t FetchRev{0};
    uint64_t Epoch{0};
    uint64_t Serial{0};
    uint64_t InvGen{0};
    uint64_t StreamoutGen{0};
    uint32_t InstUniform{0};
    uint32_t UsedMask{0};
    bool SingleInst{false};
    bool HasPerInstance{false};
    bool AllUntracked{false};
    bool StaticTrusted{false};
    uint8_t CheckCount{0};
    uint8_t ChunkCount{0};
    uint8_t Count{0};
    std::array<uint8_t, 16> SlotIdx{};
    std::array<uint32_t, 16> SlotStrides{};
    std::array<Renderer::Gx2::WriteRange, 16> Checks{};
    std::array<uint64_t, 16> ChunkIds{};
    std::array<VertexAttrInput, 32> Attrs{};
    std::array<VkBuffer, 32> Buffers{};
    std::array<VkDeviceSize, 32> Offsets{};
};

inline bool TryReplayFastInputs(FastInputMemo& Fast, uint8_t* Mem, const Program& Prog, uint64_t Rev, uint64_t Epoch,
                                uint64_t Serial, uint32_t UsedMask, const RenderState& S, uint32_t& OutCount,
                                void* OutAttrs, std::array<VkBuffer, 32>& OutBuffers,
                                std::array<VkDeviceSize, 32>& OutOffsets) {
    if (Fast.ProgId != Prog.Id || Fast.Mem != Mem || Fast.FetchRev != Rev || Fast.UsedMask != UsedMask ||
        Fast.InvGen != S.VertexInvalidationGen || Fast.StreamoutGen != S.StreamoutGen) {
        return false;
    }
    if (Fast.HasPerInstance && (Fast.SingleInst != S.SingleInstanceFetch || Fast.InstUniform != S.InstanceUniform)) {
        return false;
    }
    for (uint8_t I = 0u; I < Fast.CheckCount; ++I) {
        const auto& Ab = S.Attrib[Fast.SlotIdx[I]];
        if (Ab.GuestAddr != Fast.Checks[I].Address || Ab.Size != Fast.Checks[I].Size ||
            Ab.Stride != Fast.SlotStrides[I]) {
            return false;
        }
    }
    if (Fast.CheckCount > 0u) {
        if (Fast.AllUntracked) {
            if (Fast.Epoch != Epoch) {
                if (!Fast.StaticTrusted || !::SplatPortEngine::Renderer::Gx2::GuestWriteTrackingEnabled()) return false;
                for (uint8_t I = 0u; I < Fast.CheckCount; ++I) {
                    if (Fast.Checks[I].Generation != ::SplatPortEngine::Renderer::Gx2::GuestWriteGeneration(
                                                         Fast.Checks[I].Address, Fast.Checks[I].Size)) {
                        return false;
                    }
                }
            }
        } else {
            std::array<Renderer::Gx2::WriteRange, 16> CurChecks;
            std::memcpy(CurChecks.data(), Fast.Checks.data(), Fast.CheckCount * sizeof(Renderer::Gx2::WriteRange));
            Renderer::Gx2::WriteGenerations(Mem, CurChecks.data(), Fast.CheckCount);
            for (uint8_t I = 0u; I < Fast.CheckCount; ++I) {
                const uint64_t CurG = CurChecks[I].Generation;
                if (CurG != Renderer::Gx2::WriteUntracked
                        ? (Fast.Checks[I].Generation == Renderer::Gx2::WriteUntracked ||
                           CurG > Fast.Checks[I].Generation)
                        : (Fast.Epoch != Epoch)) {
                    return false;
                }
            }
        }
    }
    if (Fast.ChunkCount > 0u && Fast.Serial != Serial) {
        for (uint8_t I = 0u; I < Fast.ChunkCount; ++I) {
            if (!::SplatPortEngine::Renderer::Vulkan::KeepUploadSpanAlive(
                    {VK_NULL_HANDLE, 0, 0, nullptr, Fast.ChunkIds[I]})) {
                return false;
            }
        }
    }
    if ((Fast.Epoch != Epoch || Fast.Serial != Serial) && Fast.CheckCount > 0u) {
        for (uint8_t I = 0u; I < Fast.CheckCount; ++I) {
            TouchVertexBufferSlice(Mem, Fast.Checks[I].Address, Fast.Checks[I].Size, Epoch, Serial);
        }
    }
    Fast.Epoch = Epoch;
    Fast.Serial = Serial;
    OutCount = Fast.Count;
    if (OutCount) {
        std::memcpy(OutAttrs, Fast.Attrs.data(), OutCount * sizeof(VertexAttrInput));
        std::memcpy(OutBuffers.data(), Fast.Buffers.data(), OutCount * sizeof(VkBuffer));
        std::memcpy(OutOffsets.data(), Fast.Offsets.data(), OutCount * sizeof(VkDeviceSize));
    }
    return true;
}

inline void StoreFastInputs(FastInputMemo& Fast, uint8_t* Mem, const Program& Prog, uint64_t Rev, uint64_t Epoch,
                            uint64_t Serial, uint32_t UsedMask, const RenderState& S, bool HasInst, bool AllUntracked,
                            bool StaticTrusted, uint32_t CheckCount, const unsigned* CheckedSlots,
                            const Renderer::Gx2::WriteRange* Checks, uint32_t ChunkCount, const uint64_t* ChunkIds,
                            uint32_t OutCount, const void* OutAttrs, const VkBuffer* OutBuffers,
                            const VkDeviceSize* OutOffsets) {
    if (CheckCount > 16u || ChunkCount > 16u || OutCount > 32u) return;
    Fast.ProgId = Prog.Id;
    Fast.Mem = Mem;
    Fast.FetchRev = Rev;
    Fast.Epoch = Epoch;
    Fast.Serial = Serial;
    Fast.InvGen = S.VertexInvalidationGen;
    Fast.StreamoutGen = S.StreamoutGen;
    Fast.SingleInst = S.SingleInstanceFetch;
    Fast.InstUniform = S.InstanceUniform;
    Fast.UsedMask = UsedMask;
    Fast.HasPerInstance = HasInst;
    Fast.AllUntracked = AllUntracked;
    Fast.StaticTrusted = StaticTrusted;
    Fast.CheckCount = uint8_t(CheckCount);
    Fast.ChunkCount = uint8_t(ChunkCount);
    Fast.Count = uint8_t(OutCount);
    for (uint32_t I = 0u; I < CheckCount; ++I) {
        Fast.SlotIdx[I] = uint8_t(CheckedSlots[I]);
        Fast.SlotStrides[I] = S.Attrib[CheckedSlots[I]].Stride;
    }
    if (CheckCount) {
        std::memcpy(Fast.Checks.data(), Checks, CheckCount * sizeof(Renderer::Gx2::WriteRange));
        if (StaticTrusted) {
            for (uint32_t I = 0u; I < CheckCount; ++I) {
                Fast.Checks[I].Generation =
                    ::SplatPortEngine::Renderer::Gx2::GuestWriteGeneration(Fast.Checks[I].Address, Fast.Checks[I].Size);
            }
        }
    }
    if (ChunkCount) std::memcpy(Fast.ChunkIds.data(), ChunkIds, ChunkCount * sizeof(uint64_t));
    if (OutCount) {
        std::memcpy(Fast.Attrs.data(), OutAttrs, OutCount * sizeof(VertexAttrInput));
        std::memcpy(Fast.Buffers.data(), OutBuffers, OutCount * sizeof(VkBuffer));
        std::memcpy(Fast.Offsets.data(), OutOffsets, OutCount * sizeof(VkDeviceSize));
    }
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
