#pragma once

#include "Gx2/R700VulkanInterface.hpp"
#include "Backends/Vulkan/Gx2/RenderProgramTypes/Program.hpp"
#include "Backends/Vulkan/Gx2/RenderProgramTypes/PipelineSwitches.hpp"
#include "Backends/Vulkan/Gx2/RenderProgramTypes/VertexAttrSlot.hpp"

#include <array>
#include <cstdint>

namespace SplatPortEngine::Renderer::Backends::Gx2 {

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
