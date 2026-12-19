#include "Backends/Vulkan/VkInternal.hpp"
#include "Utils.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstring>
#include <vector>

namespace SplatPortEngine::Renderer::Vulkan::Detail {

static bool GpuMatchesRequest(std::string_view Request, uint32_t Index, std::string_view Name) {
    if (Request.empty()) return true;
    uint32_t RequestedIndex = 0u;
    const auto Parsed = std::from_chars(Request.data(), Request.data() + Request.size(), RequestedIndex);
    if (Parsed.ec == std::errc{} && Parsed.ptr == Request.data() + Request.size()) return RequestedIndex == Index;
    return Utils::ToLower(Name).find(Utils::ToLower(Request)) != std::string::npos;
}

static int DeviceTypeScore(VkPhysicalDeviceType Type) {
    if (Type == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) return 2;
    if (Type == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU) return 1;
    return 0;
}

bool HasExtension(const std::vector<VkExtensionProperties>& Extensions, const char* Name) {
    for (const auto& E : Extensions) {
        if (std::strcmp(E.extensionName, Name) == 0) return true;
    }
    return false;
}

void AppendValidationLayerIfAvailable(std::vector<const char*>& Layers) {
    uint32_t LayerCount = 0u;
    vkEnumerateInstanceLayerProperties(&LayerCount, nullptr);
    std::vector<VkLayerProperties> Props(LayerCount);
    vkEnumerateInstanceLayerProperties(&LayerCount, Props.data());
    for (const auto& L : Props) {
        if (std::strcmp(L.layerName, "VK_LAYER_KHRONOS_validation") == 0) {
            Layers.push_back("VK_LAYER_KHRONOS_validation");
            return;
        }
    }
    Utils::TraceLog(Utils::LogLevel::Warning, "vk", "VK_LAYER_KHRONOS_validation unavailable; val=0");
}

const char* FindMissingRequiredFeature(const VkPhysicalDeviceFeatures& Core,
                                       const VkPhysicalDeviceVulkan12Features& V12,
                                       const VkPhysicalDeviceVulkan13Features& V13) {
    struct Required {
        const char* Name;
        VkBool32 Supported;
    };
    const Required Table[] = {
        {"dynamicRendering", V13.dynamicRendering},
        {"synchronization2", V13.synchronization2},
        {"timelineSemaphore", V12.timelineSemaphore},
        {"hostQueryReset", V12.hostQueryReset},
        {"geometryShader", Core.geometryShader},
        {"independentBlend", Core.independentBlend},
        {"textureCompressionBC", Core.textureCompressionBC},
        {"imageCubeArray", Core.imageCubeArray},
        {"largePoints", Core.largePoints},
        {"shaderDemoteToHelperInvocation", V13.shaderDemoteToHelperInvocation},
    };
    for (const auto& Item : Table) {
        if (!Item.Supported) return Item.Name;
    }
    return nullptr;
}

bool PickPhysicalAndLogicalDevice(DeviceState& S, bool NativeDepth) {
    std::string GpuReq = Utils::GetEnv("SPLAT_GPU");

    uint32_t Count = 0u;
    vkEnumeratePhysicalDevices(S.Instance, &Count, nullptr);
    std::vector<VkPhysicalDevice> Devices(Count);
    vkEnumeratePhysicalDevices(S.Instance, &Count, Devices.data());

    int BestScore = -1;
    for (uint32_t Index = 0u; Index < Devices.size(); ++Index) {
        const VkPhysicalDevice Candidate = Devices[Index];
        VkPhysicalDeviceProperties Props{};
        vkGetPhysicalDeviceProperties(Candidate, &Props);
        Utils::TraceLog(Utils::LogLevel::Info, "vk", "GPU %u: %s (vendor 0x%04x)", Index, Props.deviceName,
                        Props.vendorID);
        if (!GpuMatchesRequest(GpuReq, Index, Props.deviceName) || Props.apiVersion < VK_API_VERSION_1_3) continue;

        VkPhysicalDeviceFeatures2 Core{};
        Core.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
        VkPhysicalDeviceVulkan12Features V12{};
        V12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
        VkPhysicalDeviceVulkan13Features V13{};
        V13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
        Core.pNext = &V12;
        V12.pNext = &V13;
        vkGetPhysicalDeviceFeatures2(Candidate, &Core);
        if (FindMissingRequiredFeature(Core.features, V12, V13) != nullptr) continue;

        uint32_t ExtCount = 0u;
        vkEnumerateDeviceExtensionProperties(Candidate, nullptr, &ExtCount, nullptr);
        std::vector<VkExtensionProperties> Exts(ExtCount);
        vkEnumerateDeviceExtensionProperties(Candidate, nullptr, &ExtCount, Exts.data());
        if (S.Surface != VK_NULL_HANDLE && !HasExtension(Exts, VK_KHR_SWAPCHAIN_EXTENSION_NAME)) continue;

        uint32_t Families = 0u;
        vkGetPhysicalDeviceQueueFamilyProperties(Candidate, &Families, nullptr);
        std::vector<VkQueueFamilyProperties> FamilyProps(Families);
        vkGetPhysicalDeviceQueueFamilyProperties(Candidate, &Families, FamilyProps.data());
        for (uint32_t F = 0u; F < Families; ++F) {
            constexpr VkQueueFlags kRequiredQueueFlags = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT;
            if ((FamilyProps[F].queueFlags & kRequiredQueueFlags) != kRequiredQueueFlags) continue;
            VkBool32 Present = VK_TRUE;
            if (S.Surface != VK_NULL_HANDLE &&
                vkGetPhysicalDeviceSurfaceSupportKHR(Candidate, F, S.Surface, &Present) != VK_SUCCESS) {
                continue;
            }
            if (!Present) continue;
            const int Score = DeviceTypeScore(Props.deviceType);
            if (Score > BestScore) {
                BestScore = Score;
                S.Physical = Candidate;
                S.QueueFamily = F;
            }
            break;
        }
    }
    if (S.Physical == VK_NULL_HANDLE) {
        Utils::TraceLog(Utils::LogLevel::Fatal, "vk", "No compatible Vulkan 1.3 GPU found");
        return false;
    }
    return CreateLogicalDeviceForSelectedGpu(S, NativeDepth);
}

} // namespace SplatPortEngine::Renderer::Vulkan::Detail
