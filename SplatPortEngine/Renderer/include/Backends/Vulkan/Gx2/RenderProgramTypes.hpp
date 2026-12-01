#pragma once

#include "Gx2/R700VulkanInterface.hpp"
#include "Backends/Vulkan/Gx2/RenderProgramCacheTypes.hpp"
#include "Backends/Vulkan/CompileQueue.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace SplatPortEngine::Renderer::Backends::Gx2 {

struct ProgramLayouts {
    VkDevice Device{VK_NULL_HANDLE};
    VkDescriptorSetLayout Set{VK_NULL_HANDLE};
    VkPipelineLayout Pipeline{VK_NULL_HANDLE};

    ~ProgramLayouts();
};

struct Program {
    uint32_t Id{0};
    uint64_t WarmKey{0};
    std::array<R700TranslationInfo, 2> Info{};
    std::string VsSource;
    std::string PsSource;
    std::string GsSource;
    uint32_t Rect{0};
    bool Points{false};
    VkShaderModule Vs{VK_NULL_HANDLE};
    VkShaderModule Gs{VK_NULL_HANDLE};
    std::shared_ptr<ProgramLayouts> SharedLayouts;
    VkDescriptorSetLayout SetLayout{VK_NULL_HANDLE};
    VkPipelineLayout Layout{VK_NULL_HANDLE};
    std::vector<VkDescriptorSetLayoutBinding> Bindings;
    bool Push{false};
    bool Valid{false};
    std::vector<uint8_t> DynamicUniformBindings;
    std::array<int8_t, 64> DynamicOffsetIndex{};
    std::array<uint32_t, 2> LiveBanks{};
    std::array<uint32_t, 2> LiveTextures{};
    std::array<uint32_t, 2> TexScaleMask{};
    std::vector<uint8_t> AttributeSemantics;
    ::SplatPortEngine::Renderer::Vulkan::ResolvedCompileJob<bool> Compiled;

    std::array<std::string, 2> UfBlockScratch;
    std::array<std::array<CachedUfSlot, 4>, 2> UfBlockSlots;
    std::array<uint8_t, 2> UfBlockNext{};
    std::array<uint8_t, 2> UfBlockMru{};
    CachedAttrPlan VertexFetch{};

    int DynamicOffsetSlot(uint32_t Binding) const {
        return Binding < DynamicOffsetIndex.size() ? DynamicOffsetIndex[Binding] : -1;
    }
};

struct PipelineSwitches {
    bool Discard{false};
    bool HalfZ{false};
    bool ZClip{true};
};

} // namespace SplatPortEngine::Renderer::Backends::Gx2
