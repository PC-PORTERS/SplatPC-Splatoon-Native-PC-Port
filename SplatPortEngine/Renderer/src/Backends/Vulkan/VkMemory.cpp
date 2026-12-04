#include "Backends/Vulkan/VkInternal.hpp"

#include <algorithm>
#include <array>

namespace SplatPortEngine::Renderer::Vulkan {

namespace Detail {

struct PoolAllocatorLimits {
    std::array<VkDeviceSize, VK_MAX_MEMORY_TYPES> BlockLimit{};
    std::array<VkDeviceSize, VK_MAX_MEMORY_TYPES> FreedSinceLimit{};
    std::array<uint32_t, VK_MAX_MEMORY_TYPES> MissesSinceLimit{};
};

PoolAllocatorLimits& GetLimits();
VkResult RawAllocateDeviceMemory(VkDeviceSize Size, uint32_t Type, bool Map,
                                 const VkMemoryDedicatedAllocateInfo* Dedicated, VkDeviceMemory& OutMemory,
                                 uint8_t*& OutMapped);
bool TryPoolSuballocate(uint32_t Type, bool Linear, bool Mapped, VkDeviceSize Size, VkDeviceSize Align,
                        Allocation& Out);
uint32_t EnsurePoolIndex(uint32_t Type, bool Linear, bool Mapped);
void InsertPoolBlockAndAllocate(uint32_t PoolIdx, VkDeviceMemory Memory, uint8_t* MappedPtr, VkDeviceSize BlockBytes,
                                VkDeviceSize AllocSize, VkDeviceSize Align, Allocation& Out);

inline constexpr VkDeviceSize BlockSize = 64ull << 20;
inline constexpr VkDeviceSize DedicatedThreshold = 16ull << 20;
inline constexpr VkDeviceSize MinBlockSize = 4ull << 20;
inline constexpr uint32_t BlockRetryMisses = 512u;

static VkDeviceSize AlignUp(VkDeviceSize Value, VkDeviceSize Align) {
    return (Value + Align - 1u) / Align * Align;
}

struct MemoryTypesList {
    std::array<uint32_t, VK_MAX_MEMORY_TYPES> Indices{};
    uint32_t Count{0};
};

static MemoryTypesList SelectMemoryTypes(const VkPhysicalDeviceMemoryProperties& Props, uint32_t Bits, MemoryUse Use) {
    MemoryTypesList Out;
    auto Score = [&](uint32_t Type) {
        const auto Flags = Props.memoryTypes[Type].propertyFlags;
        const int Local = (Flags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) ? 1 : 0;
        const int HostVis = (Flags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) ? 1 : 0;
        const int Coherent = (Flags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) ? 1 : 0;
        const int Cached = (Flags & VK_MEMORY_PROPERTY_HOST_CACHED_BIT) ? 1 : 0;
        if (Use == MemoryUse::DeviceLocal) return Local * 100;
        if (Use == MemoryUse::DeviceLocalMapped) return Local * 100 + HostVis * 40 + Coherent * 10;
        if (Use == MemoryUse::Readback) return Cached * 100 + Coherent * 10 + Local;
        return Local * 100 + Coherent * 10;
    };
    for (uint32_t I = 0u; I < Props.memoryTypeCount; ++I) {
        const auto Flags = Props.memoryTypes[I].propertyFlags;
        if ((Bits & (1u << I)) == 0u) continue;
        if ((Flags & (VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT | VK_MEMORY_PROPERTY_PROTECTED_BIT |
                      VK_MEMORY_PROPERTY_DEVICE_COHERENT_BIT_AMD)) != 0u) {
            continue;
        }
        if (Use != MemoryUse::DeviceLocal && Use != MemoryUse::DeviceLocalMapped &&
            (Flags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) == 0u) {
            continue;
        }
        uint32_t Pos = Out.Count++;
        while (Pos > 0u && Score(I) > Score(Out.Indices[Pos - 1u])) {
            Out.Indices[Pos] = Out.Indices[Pos - 1u];
            --Pos;
        }
        Out.Indices[Pos] = I;
    }
    return Out;
}

} // namespace Detail

Allocation AllocateMemory(const VkMemoryRequirements& Requirements, MemoryUse Use, bool LinearResource,
                          const VkMemoryDedicatedAllocateInfo* Dedicated) {
    if (Requirements.size == 0u) return {};
    const auto& MemProps = Detail::GetDeviceState().MemoryProps;
    const auto& Limits = GetCaps().Limits;
    const auto Types = Detail::SelectMemoryTypes(MemProps, Requirements.memoryTypeBits, Use);
    const bool AllowMap = (Use != MemoryUse::DeviceLocal);

    static std::array<VkDeviceSize, VK_MAX_MEMORY_TYPES> BlockLimit{};
    static std::array<uint32_t, VK_MAX_MEMORY_TYPES> MissesSinceLimit{};

    auto Retryable = [](VkResult R) { return R == VK_ERROR_OUT_OF_DEVICE_MEMORY || R == VK_ERROR_MEMORY_MAP_FAILED; };

    for (uint32_t Cand = 0u; Cand < Types.Count; ++Cand) {
        const uint32_t Type = Types.Indices[Cand];
        const auto& MemType = MemProps.memoryTypes[Type];
        if (Requirements.size > MemProps.memoryHeaps[MemType.heapIndex].size) continue;
        const bool Mapped = AllowMap && ((MemType.propertyFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) != 0u);

        Allocation Out;
        Out.Size = Requirements.size;
        Out.MemoryType = Type;
        Out.Properties = MemType.propertyFlags;

        if (Dedicated || Requirements.size >= Detail::DedicatedThreshold) {
            Out.Pool = Type;
            Out.BackingSize = Out.Size;
            const VkResult R =
                Detail::RawAllocateDeviceMemory(Out.Size, Type, Mapped, Dedicated, Out.Memory, Out.Mapped);
            if (R == VK_SUCCESS) return Out;
            if (!Retryable(R)) return {};
            continue;
        }

        const bool NonCoherent = Mapped && (Out.Properties & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) == 0u;
        const VkDeviceSize Atom = NonCoherent ? Limits.nonCoherentAtomSize : 1u;
        const VkDeviceSize Align = std::max({Requirements.alignment, VkDeviceSize(16), Atom});
        Out.Size = Detail::AlignUp(Requirements.size, Atom);

        if (Detail::TryPoolSuballocate(Type, LinearResource, Mapped, Out.Size, Align, Out)) return Out;

        const VkDeviceSize FullBlock = std::min(Detail::BlockSize, MemProps.memoryHeaps[MemType.heapIndex].size);
        if (BlockLimit[Type] != 0u && ++MissesSinceLimit[Type] >= Detail::BlockRetryMisses) {
            BlockLimit[Type] = 0u;
        }

        VkDeviceSize Want = BlockLimit[Type] ? std::min(FullBlock, BlockLimit[Type]) : FullBlock;
        VkDeviceMemory NewMem = VK_NULL_HANDLE;
        uint8_t* NewMapped = nullptr;
        VkResult Res = VK_ERROR_OUT_OF_DEVICE_MEMORY;
        while (Out.Size <= Want && Want >= Detail::MinBlockSize) {
            Res = Detail::RawAllocateDeviceMemory(Want, Type, Mapped, nullptr, NewMem, NewMapped);
            if (Res == VK_SUCCESS || !Retryable(Res)) break;
            Want /= 2u;
            BlockLimit[Type] = std::max(Want, Detail::MinBlockSize / 2u);
            MissesSinceLimit[Type] = 0u;
        }
        if (Res != VK_SUCCESS) {
            if (!Retryable(Res)) return {};
            if (Cand + 1u < Types.Count && Out.Size < Detail::MinBlockSize) continue;
            Out.Size = Requirements.size;
            Out.Pool = Type;
            Out.BackingSize = Out.Size;
            Res = Detail::RawAllocateDeviceMemory(Out.Size, Type, Mapped, nullptr, Out.Memory, Out.Mapped);
            if (Res == VK_SUCCESS) return Out;
            if (!Retryable(Res)) return {};
            continue;
        }

        const uint32_t PoolIdx = Detail::EnsurePoolIndex(Type, LinearResource, Mapped);
        Detail::InsertPoolBlockAndAllocate(PoolIdx, NewMem, NewMapped, Want, Out.Size, Align, Out);
        return Out;
    }
    return {};
}

} // namespace SplatPortEngine::Renderer::Vulkan
