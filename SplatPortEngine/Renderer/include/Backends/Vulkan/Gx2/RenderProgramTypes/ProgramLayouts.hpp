#pragma once

#include "Gx2/R700VulkanInterface.hpp"

namespace SplatPortEngine::Renderer::Backends::Gx2 {

struct ProgramLayouts {
    VkDevice Device{VK_NULL_HANDLE};
    VkDescriptorSetLayout Set{VK_NULL_HANDLE};
    VkPipelineLayout Pipeline{VK_NULL_HANDLE};

    ~ProgramLayouts();
};

} // namespace SplatPortEngine::Renderer::Backends::Gx2
