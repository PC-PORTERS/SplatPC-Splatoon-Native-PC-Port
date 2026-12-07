#include "Backends/Vulkan/Overlay.hpp"

#include <imgui_impl_vulkan.h>

#include <algorithm>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace SplatPortEngine::Renderer::Ui::Detail {

struct LoaderContext {
    VkInstance Instance{VK_NULL_HANDLE};
    VkDevice Device{VK_NULL_HANDLE};
};

struct MappedRange {
    VkDeviceSize Offset{0};
    VkDeviceSize Size{0};
};

static std::mutex& MappedRangeMutex() {
    static std::mutex Mutex;
    return Mutex;
}

static std::unordered_map<VkDeviceMemory, MappedRange>& MappedRanges() {
    static std::unordered_map<VkDeviceMemory, MappedRange> Map;
    return Map;
}

static VkDeviceSize& CachedNonCoherentAtomSize() {
    static VkDeviceSize Atom = 64u;
    return Atom;
}

static VkResult VKAPI_CALL ImGuiMapMemory(VkDevice Device, VkDeviceMemory Memory, VkDeviceSize Offset,
                                          VkDeviceSize Size, VkMemoryMapFlags Flags, void** PpData) {
    VkDeviceSize MapSize = Size;
    const VkDeviceSize Atom = std::max<VkDeviceSize>(1u, CachedNonCoherentAtomSize());
    if (Size != VK_WHOLE_SIZE && Offset == 0u && (Size % Atom) != 0u) MapSize = VK_WHOLE_SIZE;

    const VkResult Res = vkMapMemory(Device, Memory, Offset, MapSize, Flags, PpData);
    if (Res == VK_SUCCESS) {
        std::lock_guard Lock(MappedRangeMutex());
        MappedRanges()[Memory] = {Offset, MapSize};
    }
    return Res;
}

// RenderDoc treats VK_WHOLE_SIZE in vkFlushMappedMemoryRanges as the full allocation size instead of the mapped subrange.
static VkResult VKAPI_CALL ImGuiFlushMappedMemoryRanges(VkDevice Device, uint32_t RangeCount,
                                                        const VkMappedMemoryRange* Ranges) {
    if (RangeCount == 0u || !Ranges) return vkFlushMappedMemoryRanges(Device, RangeCount, Ranges);

    std::vector<VkMappedMemoryRange> Fixed(Ranges, Ranges + RangeCount);
    {
        std::lock_guard Lock(MappedRangeMutex());
        const auto& Map = MappedRanges();
        const VkDeviceSize Atom = std::max<VkDeviceSize>(1u, CachedNonCoherentAtomSize());
        for (auto& R : Fixed) {
            if (R.size != VK_WHOLE_SIZE) continue;
            const auto It = Map.find(R.memory);
            if (It == Map.end() || It->second.Size == VK_WHOLE_SIZE) continue;
            const VkDeviceSize MapEnd = It->second.Offset + It->second.Size;
            if (R.offset < MapEnd) {
                const VkDeviceSize Clamped = MapEnd - R.offset;
                if ((Clamped % Atom) == 0u) R.size = Clamped;
            }
        }
    }
    return vkFlushMappedMemoryRanges(Device, RangeCount, Fixed.data());
}

static void VKAPI_CALL ImGuiUnmapMemory(VkDevice Device, VkDeviceMemory Memory) {
    {
        std::lock_guard Lock(MappedRangeMutex());
        MappedRanges().erase(Memory);
    }
    vkUnmapMemory(Device, Memory);
}

static PFN_vkVoidFunction LoadImGuiVulkanFunction(const char* Name, void* User) {
    if (!Name) return nullptr;
    if (std::strcmp(Name, "vkMapMemory") == 0) return reinterpret_cast<PFN_vkVoidFunction>(ImGuiMapMemory);
    if (std::strcmp(Name, "vkFlushMappedMemoryRanges") == 0)
        return reinterpret_cast<PFN_vkVoidFunction>(ImGuiFlushMappedMemoryRanges);
    if (std::strcmp(Name, "vkUnmapMemory") == 0) return reinterpret_cast<PFN_vkVoidFunction>(ImGuiUnmapMemory);

    const auto* Ctx = static_cast<const LoaderContext*>(User);
    if (Ctx->Device != VK_NULL_HANDLE) {
        if (PFN_vkVoidFunction Fn = vkGetDeviceProcAddr(Ctx->Device, Name)) return Fn;
    }
    return vkGetInstanceProcAddr(Ctx->Instance, Name);
}

bool LoadImGuiVulkanFunctions(VkInstance Instance, VkPhysicalDevice Physical, VkDevice Device) {
    VkPhysicalDeviceProperties PhysProps{};
    vkGetPhysicalDeviceProperties(Physical, &PhysProps);
    CachedNonCoherentAtomSize() = std::max<VkDeviceSize>(1u, PhysProps.limits.nonCoherentAtomSize);

    LoaderContext Ctx{Instance, Device};
    return ImGui_ImplVulkan_LoadFunctions(VK_API_VERSION_1_3, LoadImGuiVulkanFunction, &Ctx);
}

void ClearImGuiMappedRanges() {
    std::lock_guard Lock(MappedRangeMutex());
    MappedRanges().clear();
}

} // namespace SplatPortEngine::Renderer::Ui::Detail
