#pragma once

#include "Backends/Vulkan/VkInternalSync.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkMemory.hpp"
#include "Backends/Vulkan/VkSync.hpp"

#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace SplatPortEngine::Renderer::Vulkan::Detail {

struct DeviceState {
    SDL_Window* Window{nullptr};
    VkInstance Instance{VK_NULL_HANDLE};
    VkDebugUtilsMessengerEXT Messenger{VK_NULL_HANDLE};
    VkPhysicalDevice Physical{VK_NULL_HANDLE};
    VkDevice Device{VK_NULL_HANDLE};
    VkQueue Queue{VK_NULL_HANDLE};
    uint32_t QueueFamily{0};
    VkSurfaceKHR Surface{VK_NULL_HANDLE};
    VkPhysicalDeviceMemoryProperties MemoryProps{};
    DeviceCaps Caps{};
    std::unordered_map<VkFormat, VkFormatProperties> FormatProps;
    bool Ready{false};
    bool DebugUtils{false};

    std::mutex QueueMutex;
    std::mutex ValidationMutex;
    uint64_t ValidationErrors{0};
    uint64_t ValidationWarnings{0};
    std::string LastValidationError;
};

} // namespace SplatPortEngine::Renderer::Vulkan::Detail
