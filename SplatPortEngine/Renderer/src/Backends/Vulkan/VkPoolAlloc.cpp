#include "Backends/Vulkan/VkInternal.hpp"

#include <algorithm>
#include <array>
#include <map>
#include <vector>

namespace SplatPortEngine::Renderer::Vulkan {

namespace Detail {

struct MemoryBlock {
    VkDeviceMemory Memory{VK_NULL_HANDLE};
    uint8_t* Mapped{nullptr};
    std::map<VkDeviceSize, VkDeviceSize> Free;
    VkDeviceSize Used{0};
    VkDeviceSize Size{0};
};

struct MemoryPool {
    uint32_t Type{0};
    bool Linear{false};
    bool Mapped{false};
    std::vector<MemoryBlock> Blocks;
};

struct PoolAllocatorState {
    std::vector<MemoryPool> Pools;
    uint64_t TotalAllocated{0};
    std::array<uint64_t, VK_MAX_MEMORY_TYPES> AllocatedByType{};
    std::array<VkDeviceSize, VK_MAX_MEMORY_TYPES> BlockLimit{};
    std::array<VkDeviceSize, VK_MAX_MEMORY_TYPES> FreedSinceLimit{};
    std::array<uint32_t, VK_MAX_MEMORY_TYPES> MissesSinceLimit{};
};

PoolAllocatorState& GetPoolState() {
    static PoolAllocatorState State;
    return State;
}

VkResult RawAllocateDeviceMemory(VkDeviceSize Size, uint32_t Type, bool Map,
                                 const VkMemoryDedicatedAllocateInfo* Dedicated, VkDeviceMemory& OutMemory,
                                 uint8_t*& OutMapped) {
    VkMemoryAllocateInfo Info{};
    Info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    Info.pNext = Dedicated;
    Info.allocationSize = Size;
    Info.memoryTypeIndex = Type;
    OutMemory = VK_NULL_HANDLE;
    OutMapped = nullptr;

    const VkDevice Device = GetDevice();
    VkResult Res = vkAllocateMemory(Device, &Info, nullptr, &OutMemory);
    if (Res != VK_SUCCESS) return Res;
    if (Map) {
        void* Ptr = nullptr;
        Res = vkMapMemory(Device, OutMemory, 0u, VK_WHOLE_SIZE, 0u, &Ptr);
        if (Res != VK_SUCCESS) {
            vkFreeMemory(Device, OutMemory, nullptr);
            OutMemory = VK_NULL_HANDLE;
            return Res;
        }
        OutMapped = static_cast<uint8_t*>(Ptr);
    }
    auto& A = GetPoolState();
    A.TotalAllocated += Size;
    A.AllocatedByType[Type] += Size;
    return VK_SUCCESS;
}

static bool BlockAllocate(MemoryBlock& Block, VkDeviceSize Size, VkDeviceSize Alignment, VkDeviceSize& OutOffset) {
    for (auto It = Block.Free.begin(); It != Block.Free.end(); ++It) {
        const VkDeviceSize Start = (It->first + Alignment - 1u) / Alignment * Alignment;
        const VkDeviceSize End = It->first + It->second;
        if (Start + Size > End) continue;
        const VkDeviceSize RangeStart = It->first;
        Block.Free.erase(It);
        if (Start > RangeStart) Block.Free[RangeStart] = Start - RangeStart;
        if (Start + Size < End) Block.Free[Start + Size] = End - (Start + Size);
        Block.Used += Size;
        OutOffset = Start;
        return true;
    }
    return false;
}

static void BlockRelease(MemoryBlock& Block, VkDeviceSize Offset, VkDeviceSize Size) {
    Block.Used -= Size;
    auto Next = Block.Free.lower_bound(Offset);
    if (Next != Block.Free.end() && Offset + Size == Next->first) {
        Size += Next->second;
        Next = Block.Free.erase(Next);
    }
    if (Next != Block.Free.begin()) {
        auto Prev = std::prev(Next);
        if (Prev->first + Prev->second == Offset) {
            Prev->second += Size;
            return;
        }
    }
    Block.Free[Offset] = Size;
}

bool TryPoolSuballocate(uint32_t Type, bool Linear, bool Mapped, VkDeviceSize Size, VkDeviceSize Align,
                        Allocation& Out) {
    auto& A = GetPoolState();
    for (uint32_t P = 0u; P < A.Pools.size(); ++P) {
        auto& Pool = A.Pools[P];
        if (Pool.Type != Type || Pool.Linear != Linear || Pool.Mapped != Mapped) continue;
        for (uint32_t B = 0u; B < Pool.Blocks.size(); ++B) {
            auto& Block = Pool.Blocks[B];
            if (Block.Memory == VK_NULL_HANDLE) continue;
            VkDeviceSize Offset = 0u;
            if (BlockAllocate(Block, Size, Align, Offset)) {
                Out.Memory = Block.Memory;
                Out.Offset = Offset;
                Out.Block = static_cast<int32_t>(B);
                Out.Pool = P;
                Out.BackingSize = Block.Size;
                Out.Mapped = Block.Mapped ? Block.Mapped + Offset : nullptr;
                return true;
            }
        }
    }
    return false;
}

uint32_t EnsurePoolIndex(uint32_t Type, bool Linear, bool Mapped) {
    auto& A = GetPoolState();
    for (uint32_t P = 0u; P < A.Pools.size(); ++P) {
        if (A.Pools[P].Type == Type && A.Pools[P].Linear == Linear && A.Pools[P].Mapped == Mapped) return P;
    }
    A.Pools.push_back({Type, Linear, Mapped, {}});
    return static_cast<uint32_t>(A.Pools.size() - 1u);
}

void InsertPoolBlockAndAllocate(uint32_t PoolIdx, VkDeviceMemory Memory, uint8_t* MappedPtr, VkDeviceSize BlockBytes,
                                VkDeviceSize AllocSize, VkDeviceSize Align, Allocation& Out) {
    auto& Pool = GetPoolState().Pools[PoolIdx];
    MemoryBlock NewBlock{Memory, MappedPtr, {{0u, BlockBytes}}, 0u, BlockBytes};
    uint32_t Idx = 0u;
    while (Idx < Pool.Blocks.size() && Pool.Blocks[Idx].Memory != VK_NULL_HANDLE) ++Idx;
    if (Idx == Pool.Blocks.size())
        Pool.Blocks.push_back(std::move(NewBlock));
    else
        Pool.Blocks[Idx] = std::move(NewBlock);

    auto& Added = Pool.Blocks[Idx];
    VkDeviceSize Offset = 0u;
    BlockAllocate(Added, AllocSize, Align, Offset);
    Out.Memory = Added.Memory;
    Out.Offset = Offset;
    Out.Block = static_cast<int32_t>(Idx);
    Out.Pool = PoolIdx;
    Out.BackingSize = Added.Size;
    Out.Mapped = Added.Mapped ? Added.Mapped + Offset : nullptr;
}

void ShutdownAllocatorPools(VkDevice Device) {
    auto& A = GetPoolState();
    for (auto& Pool : A.Pools) {
        for (auto& Block : Pool.Blocks) {
            if (Block.Memory != VK_NULL_HANDLE) vkFreeMemory(Device, Block.Memory, nullptr);
        }
    }
    A.Pools.clear();
    A.TotalAllocated = 0u;
    A.AllocatedByType.fill(0u);
    A.BlockLimit.fill(0u);
    A.FreedSinceLimit.fill(0u);
    A.MissesSinceLimit.fill(0u);
}

} // namespace Detail

void FreeMemoryNow(Allocation& Alloc) {
    if (Alloc.Memory == VK_NULL_HANDLE) return;
    auto& A = Detail::GetPoolState();
    const VkDevice Device = GetDevice();
    if (Alloc.Block < 0) {
        vkFreeMemory(Device, Alloc.Memory, nullptr);
        A.TotalAllocated -= Alloc.Size;
        A.AllocatedByType[Alloc.Pool] -= Alloc.Size;
        A.FreedSinceLimit[Alloc.Pool] += Alloc.Size;
    } else if (Alloc.Pool < A.Pools.size() && static_cast<uint32_t>(Alloc.Block) < A.Pools[Alloc.Pool].Blocks.size()) {
        auto& Blocks = A.Pools[Alloc.Pool].Blocks;
        auto& Block = Blocks[Alloc.Block];
        Detail::BlockRelease(Block, Alloc.Offset, Alloc.Size);
        const bool OtherEmpty = std::any_of(Blocks.begin(), Blocks.end(), [&](const Detail::MemoryBlock& Other) {
            return &Other != &Block && Other.Memory != VK_NULL_HANDLE && Other.Used == 0u;
        });
        if (Block.Used == 0u && OtherEmpty) {
            vkFreeMemory(Device, Block.Memory, nullptr);
            A.TotalAllocated -= Block.Size;
            const uint32_t TypeIdx = A.Pools[Alloc.Pool].Type;
            A.AllocatedByType[TypeIdx] -= Block.Size;
            A.FreedSinceLimit[TypeIdx] += Block.Size;
            Block = {};
        }
    }
    Alloc = {};
}

const VkPhysicalDeviceMemoryProperties& GetMemoryProperties() {
    return Detail::GetDeviceState().MemoryProps;
}
uint64_t GetAllocatedBytes() {
    return Detail::GetPoolState().TotalAllocated;
}

void GetMemoryUsageBreakdown(uint64_t& OutDeviceLocal, uint64_t& OutHostOnly, uint64_t& OutHostVisibleLocal) {
    OutDeviceLocal = OutHostOnly = OutHostVisibleLocal = 0u;
    const auto& Props = Detail::GetDeviceState().MemoryProps;
    const auto& ByType = Detail::GetPoolState().AllocatedByType;
    for (uint32_t I = 0u; I < Props.memoryTypeCount; ++I) {
        const auto Flags = Props.memoryTypes[I].propertyFlags;
        if ((Flags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) != 0u) {
            OutDeviceLocal += ByType[I];
            if ((Flags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) != 0u) OutHostVisibleLocal += ByType[I];
        } else {
            OutHostOnly += ByType[I];
        }
    }
}

} // namespace SplatPortEngine::Renderer::Vulkan
