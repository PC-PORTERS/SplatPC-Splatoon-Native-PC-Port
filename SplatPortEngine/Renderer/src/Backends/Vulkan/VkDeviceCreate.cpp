#include "Backends/Vulkan/VkInternal.hpp"
#include "Utils.hpp"

#include <vector>

namespace SplatPortEngine::Renderer::Vulkan::Detail {

bool CreateLogicalDeviceForSelectedGpu(DeviceState& S, bool) {
    VkPhysicalDeviceProperties Props{};
    vkGetPhysicalDeviceProperties(S.Physical, &Props);
    S.Caps.ApiVersion = Props.apiVersion;
    S.Caps.DeviceName = Props.deviceName;
    S.Caps.Limits = Props.limits;
    vkGetPhysicalDeviceMemoryProperties(S.Physical, &S.MemoryProps);

    VkPhysicalDeviceVulkan13Features F13{};
    F13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
    VkPhysicalDeviceVulkan12Features F12{};
    F12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
    F12.pNext = &F13;
    VkPhysicalDeviceFeatures2 F2{};
    F2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
    F2.pNext = &F12;
    vkGetPhysicalDeviceFeatures2(S.Physical, &F2);

    if (const char* Missing = FindMissingRequiredFeature(F2.features, F12, F13)) {
        Utils::TraceLog(Utils::LogLevel::Fatal, "vk", "Missing required Vulkan feature: %s", Missing);
        return false;
    }

    std::vector<const char*> Enable;
    if (S.Surface != VK_NULL_HANDLE) Enable.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);

    VkPhysicalDeviceVulkan13Features E13{};
    E13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
    E13.dynamicRendering = VK_TRUE;
    E13.synchronization2 = VK_TRUE;

    VkPhysicalDeviceVulkan12Features E12{};
    E12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
    E12.pNext = &E13;
    E12.timelineSemaphore = VK_TRUE;

    VkPhysicalDeviceFeatures2 E2{};
    E2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
    E2.pNext = &E12;

    float Priority = 1.0f;
    VkDeviceQueueCreateInfo QueueInfo{};
    QueueInfo.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    QueueInfo.queueFamilyIndex = S.QueueFamily;
    QueueInfo.queueCount = 1u;
    QueueInfo.pQueuePriorities = &Priority;

    VkDeviceCreateInfo DeviceInfo{};
    DeviceInfo.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    DeviceInfo.pNext = &E2;
    DeviceInfo.queueCreateInfoCount = 1u;
    DeviceInfo.pQueueCreateInfos = &QueueInfo;
    DeviceInfo.enabledExtensionCount = static_cast<uint32_t>(Enable.size());
    DeviceInfo.ppEnabledExtensionNames = Enable.data();

    const VkResult Result = vkCreateDevice(S.Physical, &DeviceInfo, nullptr, &S.Device);
    if (Result != VK_SUCCESS) {
        Utils::TraceLog(Utils::LogLevel::Fatal, "vk", "vkCreateDevice failed (%d)", static_cast<int>(Result));
        return false;
    }
    volkLoadDevice(S.Device);
    vkGetDeviceQueue(S.Device, S.QueueFamily, 0u, &S.Queue);
    return true;
}

} // namespace SplatPortEngine::Renderer::Vulkan::Detail
