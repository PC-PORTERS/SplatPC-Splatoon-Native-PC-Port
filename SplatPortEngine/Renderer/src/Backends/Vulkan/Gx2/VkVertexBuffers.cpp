#include "Gx2/RenderApi.hpp"
#include "Gx2/Perf.hpp"
#include "Gx2/FetchDecode.hpp"
#include "Gx2/WriteWatch.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/Gx2/VkVertexInputMemo.hpp"
#include "Backends/Vulkan/VkDebugDiag.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkMemory.hpp"
#include "Backends/Vulkan/VkSync.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

namespace VertexDetail {
::SplatPortEngine::Renderer::Vulkan::Buffer NullVertex{};
std::array<std::array<FastInputMemo, 2>, 1024> FastInputs{};
std::array<uint8_t, 1024> FastInputVictim{};
} // namespace VertexDetail

bool BindVertexInputs(uint8_t* Mem, Program& Prog, uint32_t& OutCount, void* OutAttrsBytes,
                      std::array<VkBuffer, 32>& OutBuffers, std::array<VkDeviceSize, 32>& OutOffsets) {
    Renderer::Gx2::PerfScope Scope(Renderer::Gx2::PerfSlot::Vertex);
    OutCount = 0;
    const auto& S = State();
    auto* OutAttrs = static_cast<VertexAttrInput*>(OutAttrsBytes);
    const auto* Fs = S.FindFetchInfo(S.ActiveFetch);
    const uint64_t Rev = Fs ? Fs->Revision : 0;
    const uint64_t Epoch = Renderer::Gx2::FrameEpoch.load(std::memory_order_relaxed);
    const uint64_t Serial = ::SplatPortEngine::Renderer::Vulkan::GetRecordingSerial();

    const std::span<const Renderer::Gx2::R700FetchAttribute> Attributes =
        Fs ? std::span<const Renderer::Gx2::R700FetchAttribute>(Fs->Attributes)
           : std::span<const Renderer::Gx2::R700FetchAttribute>{};
    const auto& Mapping = Prog.Info[0].AttributeLocations;

    auto& Plan = Prog.VertexFetch;
    if (!Plan.Valid || Plan.Revision != Rev ||
        (Plan.RegGen != S.VsImportRegGen &&
         !std::equal(Plan.Imports.begin(), Plan.Imports.end(), S.Regs.begin() + 0xA0E0u))) {
        const auto& DevLimits = ::SplatPortEngine::Renderer::Vulkan::GetCaps().Limits;
        const uint32_t Limit = std::min({32u, DevLimits.maxVertexInputAttributes, DevLimits.maxVertexInputBindings});
        Plan.Valid = true;
        Plan.Revision = Rev;
        Plan.RegGen = S.VsImportRegGen;
        Plan.InputLimit = Limit;
        Plan.UsedSlots = 0;
        Plan.Attributes.clear();
        std::copy_n(S.Regs.begin() + 0xA0E0u, 32, Plan.Imports.begin());
        std::array<bool, 256> Imported{};
        for (const uint32_t Sem : Plan.Imports) {
            if (Sem < 255u) Imported[Sem] = true;
        }
        Plan.ImportedSemantics = Imported;
        for (const auto& Attr : Attributes) {
            if (Attr.Buffer >= 32u || Attr.Semantic >= 256u || Mapping[Attr.Semantic] < 0 ||
                uint32_t(Mapping[Attr.Semantic]) >= Limit) {
                continue;
            }
            if (Imported[Attr.Semantic]) Plan.UsedSlots |= 1u << Attr.Buffer;
            const auto Native = Renderer::Gx2::GetNativeAttribute(Attr.Format);
            Plan.Attributes.push_back(
                {uint32_t(Mapping[Attr.Semantic]), Attr.Buffer, Attr.Offset, Attr.Divisor, Attr.Format,
                 Native.Components ? AttributeFormatToVk(Native.Type, Native.Components) : VK_FORMAT_UNDEFINED,
                 Attr.PerInstance, Imported[Attr.Semantic]});
        }
    } else {
        Plan.RegGen = S.VsImportRegGen;
    }
    const uint32_t Limit = Plan.InputLimit;

    uint32_t SlotHash = Prog.Id * 2654435761u ^ uint32_t(Rev);
    for (uint32_t M = Plan.UsedSlots; M != 0u; M &= M - 1u) {
        const unsigned Slot = static_cast<unsigned>(std::countr_zero(M));
        SlotHash = (SlotHash * 16777619u) ^ S.Attrib[Slot].GuestAddr ^ (S.Attrib[Slot].Size << 7);
    }
    const size_t Bucket = (SlotHash ^ (SlotHash >> 10)) & (VertexDetail::FastInputs.size() - 1u);
    auto& Set = VertexDetail::FastInputs[Bucket];
    for (size_t I = 0u; I < Set.size(); ++I) {
        if (TryReplayFastInputs(Set[I], Mem, Prog, Rev, Epoch, Serial, Plan.UsedSlots, S, OutCount, OutAttrsBytes,
                                OutBuffers, OutOffsets)) {
            return true;
        }
    }
    const uint8_t Victim = VertexDetail::FastInputVictim[Bucket];
    VertexDetail::FastInputVictim[Bucket] = Victim ^ 1u;
    auto& Fast = Set[Victim];

    std::array<Renderer::Gx2::WriteRange, 32> Checks{};
    std::array<unsigned, 32> CheckedSlots{};
    unsigned CheckCount = 0;
    for (uint32_t M = Plan.UsedSlots; M != 0u; M &= M - 1u) {
        const unsigned Slot = static_cast<unsigned>(std::countr_zero(M));
        const auto& Ab = S.Attrib[Slot];
        if (!Ab.GuestAddr || !Ab.Size || !MemoryAccessible(Mem, Ab.GuestAddr, Ab.Size)) continue;
        Checks[CheckCount] = {Ab.GuestAddr, Ab.Size};
        CheckedSlots[CheckCount++] = Slot;
    }
    Renderer::Gx2::WriteGenerations(Mem, Checks.data(), CheckCount);
    bool AllUntracked = true;
    for (unsigned I = 0; I < CheckCount; ++I) {
        if (Checks[I].Generation != Renderer::Gx2::WriteUntracked) {
            AllUntracked = false;
            break;
        }
    }
    std::array<VboSlice, 32> Vbos;
    uint32_t ValidVbos = 0u;
    uint32_t ChunkCount = 0u;
    std::array<uint64_t, 32> ChunkIds{};
    bool AllStaticTrusted = AllUntracked && CheckCount > 0u;
    for (unsigned I = 0; I < CheckCount; ++I) {
        const unsigned Slot = CheckedSlots[I];
        VkBuffer XfbBuf = VK_NULL_HANDLE;
        VkDeviceSize XfbOff = 0u;
        if (TryResolveGpuStreamoutBuffer(Mem, Checks[I].Address, Checks[I].Size, XfbBuf, XfbOff)) {
            Vbos[Slot] = {XfbBuf, XfbOff, Checks[I].Size, 0u};
            AllStaticTrusted = false;
        } else {
            if (HasPendingStreamouts() && OverlapsPendingStreamout(Checks[I].Address, Checks[I].Size)) {
                FlushStreamouts(Mem);
                Checks[I].Generation = Renderer::Gx2::WriteGeneration(Mem, Checks[I].Address, Checks[I].Size);
                if (Checks[I].Generation != Renderer::Gx2::WriteUntracked) {
                    AllUntracked = false;
                    AllStaticTrusted = false;
                }
            }
            Vbos[Slot] = CachedVertexBufferSlice(Mem, Checks[I].Address, Checks[I].Size, Checks[I].Generation,
                                                 S.Attrib[Slot].Stride);
            if (Vbos[Slot].ChunkId != 0u) ChunkIds[ChunkCount++] = Vbos[Slot].ChunkId;
            if (!Vbos[Slot].StaticTrusted) AllStaticTrusted = false;
        }
        if (Vbos[Slot].Buffer) ValidVbos |= (1u << Slot);
    }

    struct BoundLoc {
        VkFormat Format;
        uint32_t Buffer;
        uint32_t Offset;
        uint32_t Stride;
        uint32_t Rate;
        uint32_t Divisor;
    };
    std::array<BoundLoc, 32> Bound;
    uint32_t BoundMask = 0u;
    for (const auto& Attr : Plan.Attributes) {
        const bool NoVbo = (ValidVbos & (1u << Attr.Buffer)) == 0u;
        if (NoVbo || Attr.Format == VK_FORMAT_UNDEFINED) {
            if (Attr.Imported) {
                const auto& Ab = S.Attrib[Attr.Buffer];
                ::SplatPortEngine::Renderer::Vulkan::DebugDiag::NoteNullVertex(
                    Prog.Id, 0u, int32_t(Attr.Location), Attr.Buffer, Attr.GuestFormat, Ab.GuestAddr, Ab.Size,
                    Ab.Stride, NoVbo ? "no_vbo_imp" : "fmt_undef_imp");
            }
            if (NoVbo) continue;
            break;
        }
        const auto& Ab = S.Attrib[Attr.Buffer];
        uint32_t Off = Attr.Offset;
        if (Attr.PerInstance && S.SingleInstanceFetch)
            Off += (S.InstanceUniform / std::max(1u, Attr.Divisor)) * Ab.Stride;
        const uint32_t Div = Attr.PerInstance ? (S.SingleInstanceFetch ? 1u : std::max(1u, Attr.Divisor)) : 0u;
        Bound[Attr.Location] = {Attr.Format, Attr.Buffer, Off, Ab.Stride, Attr.PerInstance ? 1u : 0u, Div};
        BoundMask |= (1u << Attr.Location);
    }

    for (const unsigned Sem : Prog.AttributeSemantics) {
        const int Loc = Mapping[Sem];
        if (Loc < 0 || uint32_t(Loc) >= Limit) continue;
        if (BoundMask & (1u << Loc)) {
            const auto& B = Bound[Loc];
            OutAttrs[OutCount] = {uint32_t(Loc), B.Format, B.Stride, B.Rate, std::max(1u, B.Divisor)};
            OutBuffers[OutCount] = Vbos[B.Buffer].Buffer;
            OutOffsets[OutCount] = Vbos[B.Buffer].Offset + B.Offset;
        } else {
            if (Sem < 256u && Plan.ImportedSemantics[Sem]) {
                ::SplatPortEngine::Renderer::Vulkan::DebugDiag::NoteNullVertex(Prog.Id, Sem, Loc, 0xFFu, 0u, 0u, 0u, 0u,
                                                                               "unbound_imp");
            }
            if (!VertexDetail::NullVertex.Handle) {
                VertexDetail::NullVertex = ::SplatPortEngine::Renderer::Vulkan::CreateBuffer(
                    16, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, ::SplatPortEngine::Renderer::Vulkan::MemoryUse::Upload);
                const uint32_t Words[4] = {0, 0, 0, 0x3F800000u};
                if (VertexDetail::NullVertex.Memory.Mapped) {
                    std::memcpy(VertexDetail::NullVertex.Memory.Mapped, Words, 16);
                    ::SplatPortEngine::Renderer::Vulkan::FlushMappedMemory(VertexDetail::NullVertex.Memory, 0, 16);
                }
            }
            OutAttrs[OutCount] = {uint32_t(Loc), VK_FORMAT_R32G32B32A32_UINT, 0, 0, 1};
            OutBuffers[OutCount] = VertexDetail::NullVertex.Handle;
            OutOffsets[OutCount] = 0;
        }
        if (++OutCount == Limit) break;
    }
    if (OutCount <= 32u) {
        bool HasInst = false;
        for (const auto& A : Plan.Attributes) {
            if (A.PerInstance) {
                HasInst = true;
                break;
            }
        }
        StoreFastInputs(Fast, Mem, Prog, Rev, Epoch, Serial, Plan.UsedSlots, S, HasInst, AllUntracked,
                        AllStaticTrusted && ChunkCount == 0u, CheckCount, CheckedSlots.data(), Checks.data(),
                        ChunkCount, ChunkIds.data(), OutCount, OutAttrs, OutBuffers.data(), OutOffsets.data());
    }
    return true;
}

void ShutdownVertexBuffers() {
    for (auto& Set : VertexDetail::FastInputs) Set.fill({});
    ResetVertexBufferCache();
    ::SplatPortEngine::Renderer::Vulkan::DestroyBuffer(VertexDetail::NullVertex);
    VertexDetail::NullVertex = {};
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
