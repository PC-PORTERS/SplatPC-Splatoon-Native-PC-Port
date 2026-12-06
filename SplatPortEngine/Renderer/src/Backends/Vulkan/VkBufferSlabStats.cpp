#include "Backends/Vulkan/VkBufferSlabDetail.hpp"
#include "Backends/Vulkan/VkInternal.hpp"

#include <algorithm>

namespace SplatPortEngine::Renderer::Vulkan {

namespace SlabDetail {

SlabManagerState& GetSlabState() {
    static SlabManagerState State;
    return State;
}

void CoalesceFreeRange(std::vector<FreeRange>& Free, VkDeviceSize Offset, VkDeviceSize Size) {
    auto It = std::lower_bound(Free.begin(), Free.end(), Offset,
                               [](const FreeRange& R, VkDeviceSize Off) { return R.Offset < Off; });
    It = Free.insert(It, {Offset, Size});
    if (It != Free.begin()) {
        auto Prev = std::prev(It);
        if (Prev->Offset + Prev->Size == It->Offset) {
            Prev->Size += It->Size;
            It = Free.erase(It);
        }
    }
    auto Next = std::next(It);
    if (Next != Free.end() && It->Offset + It->Size == Next->Offset) {
        It->Size += Next->Size;
        Free.erase(Next);
    }
}

void ReturnRangeNow(uint64_t Epoch, uint32_t Index, uint32_t Gen, VkDeviceSize Offset, VkDeviceSize Size) {
    auto& S = GetSlabState();
    if (S.Epoch != Epoch || Index >= S.Slabs.size()) return;
    auto& Slab = S.Slabs[Index];
    if (!Slab.Buf.Handle || Slab.Generation != Gen) return;
    CoalesceFreeRange(Slab.Free, Offset, Size);
    S.TotalAllocatedBytes = (S.TotalAllocatedBytes >= Size) ? (S.TotalAllocatedBytes - Size) : 0u;
    if (Slab.Free.size() == 1u && Slab.Free[0].Offset == 0u && Slab.Free[0].Size == SlabSize) {
        const bool OtherEmpty = std::any_of(S.Slabs.begin(), S.Slabs.end(), [&](const BufferSlab& Other) {
            return &Other != &Slab && Other.Buf.Handle && Other.Free.size() == 1u && Other.Free[0].Offset == 0u &&
                   Other.Free[0].Size == SlabSize;
        });
        if (OtherEmpty) {
            vkDestroyBuffer(GetDevice(), Slab.Buf.Handle, nullptr);
            FreeMemoryNow(Slab.Buf.Memory);
            Slab.Buf = {};
            Slab.Free.clear();
            ++Slab.Generation;
        }
    }
}

} // namespace SlabDetail

uint32_t GetBufferSlabCount() {
    uint32_t Count = 0u;
    for (const auto& Slab : SlabDetail::GetSlabState().Slabs) {
        if (Slab.Buf.Handle) ++Count;
    }
    return Count;
}

uint64_t GetBufferSlabAllocatedBytes() {
    return SlabDetail::GetSlabState().TotalAllocatedBytes;
}

namespace Detail {

void ShutdownBufferSlabs(VkDevice Device) {
    auto& S = SlabDetail::GetSlabState();
    ++S.Epoch;
    for (auto& Slab : S.Slabs) {
        if (Slab.Buf.Handle != VK_NULL_HANDLE) vkDestroyBuffer(Device, Slab.Buf.Handle, nullptr);
        FreeMemoryNow(Slab.Buf.Memory);
    }
    S.Slabs.clear();
    S.TotalAllocatedBytes = 0u;
}

} // namespace Detail

} // namespace SplatPortEngine::Renderer::Vulkan
