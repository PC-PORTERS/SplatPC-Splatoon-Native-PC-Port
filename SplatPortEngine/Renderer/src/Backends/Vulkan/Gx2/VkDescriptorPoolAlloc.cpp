#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkSync.hpp"

#include <algorithm>
#include <utility>
#include <vector>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

void ResetDescriptorBindings();

namespace DescriptorAllocDetail {
VkDescriptorPool ActivePool{VK_NULL_HANDLE};
uint64_t PoolSerial{0};
std::vector<std::pair<uint64_t, VkDescriptorPool>> RetiredPools;
std::vector<VkDescriptorPool> FreePools;
} // namespace DescriptorAllocDetail

void RetireActiveDescriptorPool(bool ReclaimCompleted) {
    if (DescriptorAllocDetail::ActivePool) {
        DescriptorAllocDetail::RetiredPools.emplace_back(DescriptorAllocDetail::PoolSerial,
                                                         DescriptorAllocDetail::ActivePool);
        DescriptorAllocDetail::ActivePool = VK_NULL_HANDLE;
    }
    if (!ReclaimCompleted) return;
    const uint64_t Done = ::SplatPortEngine::Renderer::Vulkan::GetKnownCompletedSerial();
    for (auto It = DescriptorAllocDetail::RetiredPools.begin(); It != DescriptorAllocDetail::RetiredPools.end();) {
        if (It->first <= Done) {
            DescriptorAllocDetail::FreePools.push_back(It->second);
            It = DescriptorAllocDetail::RetiredPools.erase(It);
        } else {
            ++It;
        }
    }
}

VkDescriptorSet AllocatePoolDescriptorSet(VkDescriptorSetLayout SetLayout, uint64_t Serial) {
    for (unsigned Attempt = 0u; Attempt < 2u; ++Attempt) {
        if (!DescriptorAllocDetail::ActivePool) {
            if (!DescriptorAllocDetail::FreePools.empty()) {
                DescriptorAllocDetail::ActivePool = DescriptorAllocDetail::FreePools.back();
                DescriptorAllocDetail::FreePools.pop_back();
                vkResetDescriptorPool(::SplatPortEngine::Renderer::Vulkan::GetDevice(),
                                      DescriptorAllocDetail::ActivePool, 0);
            } else {
                const VkDescriptorPoolSize Sizes[3] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 4096},
                                                       {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 4096},
                                                       {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 8192}};
                VkDescriptorPoolCreateInfo Pi{};
                Pi.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
                Pi.maxSets = 2048;
                Pi.poolSizeCount = 3;
                Pi.pPoolSizes = Sizes;
                if (vkCreateDescriptorPool(::SplatPortEngine::Renderer::Vulkan::GetDevice(), &Pi, nullptr,
                                           &DescriptorAllocDetail::ActivePool) != VK_SUCCESS) {
                    return VK_NULL_HANDLE;
                }
            }
            DescriptorAllocDetail::PoolSerial = Serial;
        }
        VkDescriptorSetAllocateInfo Ai{};
        Ai.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        Ai.descriptorPool = DescriptorAllocDetail::ActivePool;
        Ai.descriptorSetCount = 1;
        Ai.pSetLayouts = &SetLayout;
        VkDescriptorSet Set = VK_NULL_HANDLE;
        if (vkAllocateDescriptorSets(::SplatPortEngine::Renderer::Vulkan::GetDevice(), &Ai, &Set) == VK_SUCCESS) {
            DescriptorAllocDetail::PoolSerial = std::max(DescriptorAllocDetail::PoolSerial, Serial);
            return Set;
        }
        RetireActiveDescriptorPool(false);
    }
    return VK_NULL_HANDLE;
}

void ClearDescriptorSetCache();

VkDescriptorSet BuildAndUpdateDescriptorSet(VkDescriptorSetLayout SetLayout, uint64_t Serial,
                                            const VkWriteDescriptorSet* Writes, uint32_t WriteCount,
                                            const bool* IsDynamic) {
    VkDescriptorSet Set = AllocatePoolDescriptorSet(SetLayout, Serial);
    if (!Set) return VK_NULL_HANDLE;
    std::array<VkWriteDescriptorSet, StageDescriptors::MaxWrites> Updates{};
    std::array<VkDescriptorBufferInfo, StageDescriptors::MaxBuffers> BufInfos{};
    uint32_t BufCount = 0u;
    for (uint32_t I = 0u; I < WriteCount; ++I) {
        Updates[I] = Writes[I];
        Updates[I].dstSet = Set;
        if (IsDynamic[I]) {
            BufInfos[BufCount] = *Writes[I].pBufferInfo;
            BufInfos[BufCount].offset = 0;
            Updates[I].pBufferInfo = &BufInfos[BufCount++];
            Updates[I].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
        }
    }
    vkUpdateDescriptorSets(::SplatPortEngine::Renderer::Vulkan::GetDevice(), WriteCount, Updates.data(), 0, nullptr);
    return Set;
}

void ShutdownDescriptorPools() {
    const VkDevice Dev = ::SplatPortEngine::Renderer::Vulkan::GetDevice();
    if (Dev) {
        if (DescriptorAllocDetail::ActivePool) vkDestroyDescriptorPool(Dev, DescriptorAllocDetail::ActivePool, nullptr);
        for (const auto& [Ser, Pool] : DescriptorAllocDetail::RetiredPools) vkDestroyDescriptorPool(Dev, Pool, nullptr);
        for (VkDescriptorPool Pool : DescriptorAllocDetail::FreePools) vkDestroyDescriptorPool(Dev, Pool, nullptr);
    }
    DescriptorAllocDetail::ActivePool = VK_NULL_HANDLE;
    DescriptorAllocDetail::RetiredPools.clear();
    DescriptorAllocDetail::FreePools.clear();
    ClearDescriptorSetCache();
    ResetDescriptorBindings();
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
