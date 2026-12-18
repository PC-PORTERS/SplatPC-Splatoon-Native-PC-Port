#pragma once

#include "Gx2/R700VulkanInterface.hpp"
#include "Backends/Vulkan/Gx2/RenderProgramCacheTypes.hpp"
#include "Backends/Vulkan/Gx2/RenderProgramTypes/ProgramLayouts.hpp"
#include "Backends/Vulkan/CompileQueue.hpp"
#include "Backends/Vulkan/VkShader.hpp"

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace SplatPortEngine::Renderer::Backends::Gx2 {

struct Program {
    uint32_t Id{0};
    uint64_t WarmKey{0};
    std::array<Renderer::Gx2::R700TranslationInfo, 2> Info{};
    std::string VsSource;
    std::string PsSource;
    std::string GsSource;
    ::SplatPortEngine::Renderer::Vulkan::ShaderModuleKey VsKey{};
    ::SplatPortEngine::Renderer::Vulkan::ShaderModuleKey PsKey{};
    ::SplatPortEngine::Renderer::Vulkan::ShaderModuleKey GsKey{};
    uint32_t Rect{0};
    bool Points{false};
    VkShaderModule Vs{VK_NULL_HANDLE};
    VkShaderModule Ps{VK_NULL_HANDLE};
    VkShaderModule Gs{VK_NULL_HANDLE};
    std::shared_ptr<ProgramLayouts> SharedLayouts;
    VkDescriptorSetLayout SetLayout{VK_NULL_HANDLE};
    VkPipelineLayout Layout{VK_NULL_HANDLE};
    std::vector<VkDescriptorSetLayoutBinding> Bindings;
    bool Push{false};
    bool Valid{false};
    bool AsyncAttempted{false};
    std::atomic<uint8_t> DemandState{0};
    std::vector<uint8_t> DynamicUniformBindings;
    std::array<int8_t, 64> DynamicOffsetIndex{};
    std::array<uint32_t, 2> LiveBanks{};
    std::array<uint32_t, 2> LiveTextures{};
    std::array<uint32_t, 2> TexScaleMask{};
    std::vector<uint8_t> AttributeSemantics;
    ::SplatPortEngine::Renderer::Vulkan::ResolvedCompileJob<bool> Compiled;
    ::SplatPortEngine::Renderer::Vulkan::ResolvedCompileJob<bool> PsGlslJob;

    std::array<std::string, 2> UfBlockScratch;
    std::array<std::array<CachedUfSlot, 4>, 2> UfBlockSlots;
    std::array<CachedUfFast, 2> UfFast;
    std::array<CachedStageUniforms, 2> StageUniformCache;
    std::array<CachedStageTextures, 2> StageTexCache;
    std::array<uint8_t, 2> UfBlockNext{};
    std::array<uint8_t, 2> UfBlockMru{};
    CachedAttrPlan VertexFetch{};

    int DynamicOffsetSlot(uint32_t Binding) const {
        return Binding < DynamicOffsetIndex.size() ? DynamicOffsetIndex[Binding] : -1;
    }
};

} // namespace SplatPortEngine::Renderer::Backends::Gx2
