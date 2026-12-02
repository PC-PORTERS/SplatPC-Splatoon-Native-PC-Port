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
    std::array<CachedUfFast, 2> UfFast;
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
    uint8_t LogicOp{0xCCu};
};

struct VertexAttrSlot {
    uint32_t Location{0};
    VkFormat Format{VK_FORMAT_UNDEFINED};
    uint32_t Stride{0};
    uint32_t Rate{0};
    uint32_t Divisor{1};
};

struct WarmPipelineSpec {
    Program* Prog{nullptr};
    VkPrimitiveTopology Topology{VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST};
    std::array<VkFormat, 8> Colors{};
    std::array<VkPipelineColorBlendAttachmentState, 8> Blend{};
    VkFormat Depth{VK_FORMAT_UNDEFINED};
    bool Stencil{false};
    uint32_t PsUintMask{0};
    uint32_t PsSintMask{0};
    uint32_t InputCount{0};
    std::array<VertexAttrSlot, 32> InputAttrs{};
    PipelineSwitches Sw{};
};

} // namespace SplatPortEngine::Renderer::Backends::Gx2
