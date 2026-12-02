#include "Gx2/RenderApi.hpp"
#include "Gx2/FetchDecode.hpp"
#include "Gx2/Perf.hpp"
#include "Gx2/WriteWatch.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Utils/Binary.hpp"
#include "Backends/Vulkan/VkDebugDiag.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkMemory.hpp"
#include "Backends/Vulkan/VkSync.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <unordered_map>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

struct VertexAttrInput {
    uint32_t Location{0};
    VkFormat Format{VK_FORMAT_UNDEFINED};
    uint32_t Stride{0};
    uint32_t Rate{0};
    uint32_t Divisor{1};
};

struct VertexKey {
    const uint8_t* Mem{nullptr};
    uint32_t Addr{0};
    uint32_t Size{0};
    bool operator==(const VertexKey& Other) const = default;
};

struct VertexKeyHash {
    size_t operator()(const VertexKey& K) const noexcept {
        return size_t(Utils::Avalanche64((uint64_t(K.Addr) << 32) ^ K.Size ^ uintptr_t(K.Mem)));
    }
};

struct CachedVertexBuffer {
    ::SplatPortEngine::Renderer::Vulkan::Buffer Buf{};
    uint64_t Written{0};
    uint64_t Hash{0};
    uint64_t Epoch{0};
    uint64_t LastUse{0};
    uint64_t LastSerial{0};
    bool Valid{false};
};

struct VboSlice {
    VkBuffer Buffer{VK_NULL_HANDLE};
    VkDeviceSize Offset{0};
    uint32_t Size{0};
};

namespace VertexDetail {
std::unordered_map<VertexKey, CachedVertexBuffer, VertexKeyHash> Buffers;
::SplatPortEngine::Renderer::Vulkan::Buffer NullVertex{};
uint64_t VertexClock{0};
} // namespace VertexDetail

static VboSlice CachedVertexBufferSlice(uint8_t* Mem, uint32_t Addr, uint32_t Size, uint64_t Written, uint32_t Stride) {
    const uint64_t Padding = std::max<uint64_t>(
        16u,
        std::min<uint64_t>(Stride, ::SplatPortEngine::Renderer::Vulkan::GetCaps().Limits.maxVertexInputBindingStride));
    const uint64_t StorageSize = uint64_t(Size) + Padding;
    const VertexKey Key{Mem, Addr, Size};
    auto& B = VertexDetail::Buffers[Key];
    B.LastUse = ++VertexDetail::VertexClock;

    const bool Untracked = (Written == WriteUntracked);
    const uint64_t Epoch = FrameEpoch.load(std::memory_order_relaxed);
    bool Hit = false;
    uint64_t Content = 0;
    if (B.Valid && B.Buf.Size >= StorageSize) {
        if (Untracked) {
            if ((Content = Utils::HashBytes(Mem + Addr, Size)) == B.Hash) {
                B.Epoch = Epoch;
                Hit = true;
            }
        } else {
            Hit = Written <= B.Written;
        }
    }
    if (Hit) {
        B.LastSerial = ::SplatPortEngine::Renderer::Vulkan::GetRecordingSerial();
        return {B.Buf.Handle, 0, Size};
    }

    RecordPerfBytes(PerfBytes::Vertex, Size);
    ++Counters().VertexUploads;
    if (Untracked && !Content) Content = Utils::HashBytes(Mem + Addr, Size);
    if (!B.Buf.Handle || B.Buf.Size < StorageSize ||
        B.LastSerial > ::SplatPortEngine::Renderer::Vulkan::GetKnownCompletedSerial()) {
        ::SplatPortEngine::Renderer::Vulkan::DestroyBuffer(B.Buf);
        B.Buf = ::SplatPortEngine::Renderer::Vulkan::CreateBuffer(
            StorageSize, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, ::SplatPortEngine::Renderer::Vulkan::MemoryUse::Upload);
    }
    if (!B.Buf.Handle || !B.Buf.Memory.Mapped) {
        B.Valid = false;
        return {};
    }
    std::memcpy(B.Buf.Memory.Mapped, Mem + Addr, Size);
    if (B.Buf.Size > Size) std::memset(static_cast<uint8_t*>(B.Buf.Memory.Mapped) + Size, 0, size_t(B.Buf.Size - Size));
    if (!::SplatPortEngine::Renderer::Vulkan::FlushMappedMemory(B.Buf.Memory, 0, B.Buf.Size)) {
        B.Valid = false;
        return {};
    }
    B.Valid = true;
    B.Written = Written;
    if (Untracked) {
        B.Hash = Content;
        B.Epoch = Epoch;
    }
    B.LastSerial = ::SplatPortEngine::Renderer::Vulkan::GetRecordingSerial();
    return {B.Buf.Handle, 0, Size};
}

bool BindVertexInputs(uint8_t* Mem, Program& Prog, uint32_t& OutCount, void* OutAttrsBytes,
                      std::array<VkBuffer, 32>& OutBuffers, std::array<VkDeviceSize, 32>& OutOffsets) {
    OutCount = 0;
    const auto& S = State();
    auto* OutAttrs = static_cast<VertexAttrInput*>(OutAttrsBytes);
    const auto* Fs = S.FindFetchInfo(S.ActiveFetch);
    const std::span<const R700FetchAttribute> Attributes =
        Fs ? std::span<const R700FetchAttribute>(Fs->Attributes) : std::span<const R700FetchAttribute>{};
    const auto& Mapping = Prog.Info[0].AttributeLocations;
    const auto& DevLimits = ::SplatPortEngine::Renderer::Vulkan::GetCaps().Limits;
    const uint32_t Limit = std::min({32u, DevLimits.maxVertexInputAttributes, DevLimits.maxVertexInputBindings});

    auto& Plan = Prog.VertexFetch;
    const uint64_t Rev = Fs ? Fs->Revision : 0;
    if (!Plan.Valid || Plan.Revision != Rev || Plan.InputLimit != Limit ||
        !std::equal(Plan.Imports.begin(), Plan.Imports.end(), S.Regs.begin() + 0xA0E0u)) {
        Plan.Valid = true;
        Plan.Revision = Rev;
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
            const auto Native = GetNativeAttribute(Attr.Format);
            Plan.Attributes.push_back(
                {uint32_t(Mapping[Attr.Semantic]), Attr.Buffer, Attr.Offset, Attr.Divisor, Attr.Format,
                 Native.Components ? AttributeFormatToVk(Native.Type, Native.Components) : VK_FORMAT_UNDEFINED,
                 Attr.PerInstance, Imported[Attr.Semantic]});
        }
    }

    std::array<WriteRange, 32> Checks{};
    std::array<unsigned, 32> CheckedSlots{};
    unsigned CheckCount = 0;
    for (uint32_t M = Plan.UsedSlots; M != 0u; M &= M - 1u) {
        const unsigned Slot = static_cast<unsigned>(std::countr_zero(M));
        const auto& Ab = S.Attrib[Slot];
        if (!Ab.GuestAddr || !Ab.Size || !MemoryAccessible(Mem, Ab.GuestAddr, Ab.Size)) continue;
        if (HasPendingStreamouts()) FlushStreamoutsIfOverlaps(Mem, Ab.GuestAddr, Ab.Size);
        Checks[CheckCount] = {Ab.GuestAddr, Ab.Size};
        CheckedSlots[CheckCount++] = Slot;
    }
    WriteGenerations(Mem, Checks.data(), CheckCount);
    std::array<VboSlice, 32> Vbos{};
    for (unsigned I = 0; I < CheckCount; ++I) {
        const unsigned Slot = CheckedSlots[I];
        Vbos[Slot] = CachedVertexBufferSlice(Mem, Checks[I].Address, Checks[I].Size, Checks[I].Generation,
                                             S.Attrib[Slot].Stride);
    }

    struct BoundLoc {
        VkFormat Format{VK_FORMAT_UNDEFINED};
        uint32_t Buffer{0};
        uint32_t Offset{0};
        uint32_t Stride{0};
        uint32_t Rate{0};
        uint32_t Divisor{0};
    };
    std::array<BoundLoc, 32> Bound{};
    for (const auto& Attr : Plan.Attributes) {
        const bool NoVbo = !Vbos[Attr.Buffer].Buffer;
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
    }

    for (const unsigned Sem : Prog.AttributeSemantics) {
        const int Loc = Mapping[Sem];
        if (Loc < 0 || uint32_t(Loc) >= Limit) continue;
        if (Bound[Loc].Format != VK_FORMAT_UNDEFINED) {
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
    return true;
}

void ShutdownVertexBuffers() {
    for (auto& [Key, B] : VertexDetail::Buffers) ::SplatPortEngine::Renderer::Vulkan::DestroyBuffer(B.Buf);
    VertexDetail::Buffers.clear();
    ::SplatPortEngine::Renderer::Vulkan::DestroyBuffer(VertexDetail::NullVertex);
    VertexDetail::NullVertex = {};
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
