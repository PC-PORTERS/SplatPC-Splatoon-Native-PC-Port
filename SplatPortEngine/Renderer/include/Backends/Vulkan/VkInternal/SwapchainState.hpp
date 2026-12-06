#pragma once

#include "Backends/Vulkan/VkInternalSync.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkMemory.hpp"
#include "Backends/Vulkan/VkSync.hpp"

#include <array>
#include <cstdint>
#include <vector>

namespace SplatPortEngine::Renderer::Vulkan::Detail {

struct SwapchainState {
    VkSwapchainKHR Handle{VK_NULL_HANDLE};
    VkFormat Format{VK_FORMAT_UNDEFINED};
    VkExtent2D Extent{};
    std::vector<VkImage> Images;
    std::vector<VkImageView> Views;
    std::vector<VkSemaphore> Rendered;
    std::array<VkSemaphore, 3> Acquired{};
    std::array<uint64_t, 3> SlotSerial{};
    unsigned Slot{0};
    VkPresentModeKHR Mode{VK_PRESENT_MODE_FIFO_KHR};
    bool Gsync{false};

    uint64_t PresentCount{0};
    bool CapturePresents{false};
    std::vector<uint8_t> LastPresent;
    uint32_t LastPresentWidth{0};
    uint32_t LastPresentHeight{0};
};

} // namespace SplatPortEngine::Renderer::Vulkan::Detail
