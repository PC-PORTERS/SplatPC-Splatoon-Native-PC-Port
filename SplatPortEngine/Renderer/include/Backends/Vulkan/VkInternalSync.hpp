#pragma once

#include <volk.h>

#include <cstdint>
#include <functional>

namespace SplatPortEngine::Renderer::Vulkan::Detail {

struct PooledCommand {
    VkCommandBuffer Cb{VK_NULL_HANDLE};
    uint64_t Serial{0};
};

struct DeferredEntry {
    uint64_t Serial{0};
    std::function<void()> Fn;
};

} // namespace SplatPortEngine::Renderer::Vulkan::Detail
