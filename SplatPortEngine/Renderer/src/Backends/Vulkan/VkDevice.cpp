#include "Backends/Vulkan/VkInternal.hpp"
#include "Backends/Vulkan/PresentFx.hpp"
#include "Backends/Vulkan/VkDebugDiag.hpp"
#include "Utils.hpp"
#include "Backends/Vulkan/VkImages.hpp"
#include "Backends/Vulkan/VkShader.hpp"
#include "Backends/Vulkan/VkSwapchain.hpp"
#include "Backends/Vulkan/Overlay.hpp"
#include "Ui/ImGuiOverlay.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>

#include <cstring>

namespace SplatPortEngine::Renderer::Vulkan {

namespace Detail {

DeviceState& GetDeviceState() {
    static DeviceState State;
    return State;
}

static VKAPI_ATTR VkBool32 VKAPI_CALL DebugMessengerCallback(VkDebugUtilsMessageSeverityFlagBitsEXT Severity,
                                                             VkDebugUtilsMessageTypeFlagsEXT,
                                                             const VkDebugUtilsMessengerCallbackDataEXT* Data, void*) {
    auto& S = GetDeviceState();
    std::lock_guard Lock(S.ValidationMutex);
    const bool IsError = (Severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT) != 0;
    uint64_t& Count = IsError ? S.ValidationErrors : S.ValidationWarnings;
    ++Count;
    if (IsError) S.LastValidationError = Data && Data->pMessage ? Data->pMessage : "";
    if (Count <= 64u || (Count & (Count - 1u)) == 0u) {
        Utils::TraceLog(IsError ? Utils::LogLevel::Error : Utils::LogLevel::Warning, "vk", "%s #%llu: %s",
                        IsError ? "VALIDATION ERROR" : "validation warning", static_cast<unsigned long long>(Count),
                        Data && Data->pMessage ? Data->pMessage : "");
    }
    return VK_FALSE;
}

} // namespace Detail

bool InitDevice(SDL_Window* Window, bool NativeDepth) {
    auto& S = Detail::GetDeviceState();
    if (S.Ready) return true;
    S.FormatProps.clear();
    S.Window = Window;

    if (volkInitialize() != VK_SUCCESS) {
        Utils::TraceLog(Utils::LogLevel::Fatal, "vk", "Vulkan loader is not available");
        return false;
    }
    if (volkGetInstanceVersion() < VK_API_VERSION_1_3) {
        Utils::TraceLog(Utils::LogLevel::Fatal, "vk", "Vulkan 1.3 is required");
        return false;
    }

    std::vector<const char*> Extensions;
    if (Window) {
        Uint32 Count = 0u;
        const char* const* SdlExts = SDL_Vulkan_GetInstanceExtensions(&Count);
        if (SdlExts) Extensions.assign(SdlExts, SdlExts + Count);
    }

    uint32_t ExtCount = 0u;
    vkEnumerateInstanceExtensionProperties(nullptr, &ExtCount, nullptr);
    std::vector<VkExtensionProperties> Available(ExtCount);
    vkEnumerateInstanceExtensionProperties(nullptr, &ExtCount, Available.data());
    S.DebugUtils = Detail::HasExtension(Available, VK_EXT_DEBUG_UTILS_EXTENSION_NAME);

    std::string ValEnv = Utils::GetEnv("SPLAT_VK_VALIDATION");
    const bool Validation = DebugDiag::ValidationEnabledByDefault();
    const bool SyncValidation = Validation && (ValEnv == "sync" || ValEnv == "2");

    std::vector<const char*> Layers;
    if (Validation) Detail::AppendValidationLayerIfAvailable(Layers);
    if (S.DebugUtils) Extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);

    VkApplicationInfo AppInfo{};
    AppInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    AppInfo.pApplicationName = "Splatoon Native Port";
    AppInfo.pEngineName = "SplatPortEngine";
    AppInfo.apiVersion = VK_API_VERSION_1_3;

    VkInstanceCreateInfo CreateInfo{};
    CreateInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    CreateInfo.pApplicationInfo = &AppInfo;
    CreateInfo.enabledExtensionCount = static_cast<uint32_t>(Extensions.size());
    CreateInfo.ppEnabledExtensionNames = Extensions.data();
    CreateInfo.enabledLayerCount = static_cast<uint32_t>(Layers.size());
    CreateInfo.ppEnabledLayerNames = Layers.data();

    VkValidationFeatureEnableEXT Enables[] = {VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT};
    VkValidationFeaturesEXT Features{};
    Features.sType = VK_STRUCTURE_TYPE_VALIDATION_FEATURES_EXT;
    Features.enabledValidationFeatureCount = 1u;
    Features.pEnabledValidationFeatures = Enables;
    if (!Layers.empty() && SyncValidation) CreateInfo.pNext = &Features;

    if (vkCreateInstance(&CreateInfo, nullptr, &S.Instance) != VK_SUCCESS) {
        Utils::TraceLog(Utils::LogLevel::Fatal, "vk", "vkCreateInstance failed");
        return false;
    }
    volkLoadInstance(S.Instance);
    S.Caps.Validation = !Layers.empty();
    S.Caps.SyncValidation = S.Caps.Validation && SyncValidation;

    if (S.DebugUtils && S.Caps.Validation) {
        VkDebugUtilsMessengerCreateInfoEXT Msg{};
        Msg.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT;
        Msg.messageSeverity =
            VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
        Msg.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                          VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
        Msg.pfnUserCallback = Detail::DebugMessengerCallback;
        vkCreateDebugUtilsMessengerEXT(S.Instance, &Msg, nullptr, &S.Messenger);
    }

    if (Window && !SDL_Vulkan_CreateSurface(Window, S.Instance, nullptr, &S.Surface)) {
        Utils::TraceLog(Utils::LogLevel::Fatal, "vk", "SDL_Vulkan_CreateSurface failed: %s", SDL_GetError());
        return false;
    }
    if (!Detail::PickPhysicalAndLogicalDevice(S, NativeDepth)) return false;

    S.Caps.D24S8 = FormatSupports(VK_FORMAT_D24_UNORM_S8_UINT, VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT |
                                                                   VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
                                                                   VK_FORMAT_FEATURE_TRANSFER_SRC_BIT);
    S.Caps.D32S8 = FormatSupports(VK_FORMAT_D32_SFLOAT_S8_UINT, VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT |
                                                                    VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
                                                                    VK_FORMAT_FEATURE_TRANSFER_SRC_BIT);
    Detail::InitSyncObjects(S.Device, S.QueueFamily);
    SetShaderDeviceHooks({GetDevice, nullptr});
    S.Ready = true;

    Utils::TraceLog(Utils::LogLevel::Info, "vk", "Selected GPU: %s (val=%d push_desc=%d border=%d xfb=%d)",
                    S.Caps.DeviceName.c_str(), S.Caps.Validation ? 1 : 0, S.Caps.PushDescriptor ? 1 : 0,
                    S.Caps.CustomBorderColor ? 1 : 0, S.Caps.TransformFeedback ? 1 : 0);
    if (S.Surface != VK_NULL_HANDLE && !CreateOrRecreateSwapchain()) {
        Utils::TraceLog(Utils::LogLevel::Warning, "vk", "Swapchain creation deferred until window is visible");
    }
    return true;
}

void ShutdownDevice() {
    auto& S = Detail::GetDeviceState();
    S.FormatProps.clear();
    if (S.Device == VK_NULL_HANDLE) return;

    {
        std::lock_guard QueueLock(S.QueueMutex);
        vkDeviceWaitIdle(S.Device);
    }
    Ui::ShutdownOverlay();
    PresentFx::Shutdown();
    ShutdownShaderCache();
    Detail::PollCompletedSubmissions();
    Detail::ShutdownSamplerAndImageCounters(S.Device);
    Detail::ResetImageCounters();
    Detail::ShutdownUploadChunks(S.Device);
    DestroySwapchain();
    Detail::ShutdownSyncObjects(S.Device);
    Detail::ShutdownBufferSlabs(S.Device);
    Detail::ShutdownAllocatorPools(S.Device);

    vkDestroyDevice(S.Device, nullptr);
    S.Device = VK_NULL_HANDLE;
    if (S.Surface != VK_NULL_HANDLE) vkDestroySurfaceKHR(S.Instance, S.Surface, nullptr);
    S.Surface = VK_NULL_HANDLE;
    if (S.Messenger != VK_NULL_HANDLE) vkDestroyDebugUtilsMessengerEXT(S.Instance, S.Messenger, nullptr);
    S.Messenger = VK_NULL_HANDLE;
    vkDestroyInstance(S.Instance, nullptr);
    S.Instance = VK_NULL_HANDLE;
    S.Ready = false;
    S.Physical = VK_NULL_HANDLE;
    S.Queue = VK_NULL_HANDLE;
}

bool IsDeviceReady() {
    return Detail::GetDeviceState().Ready;
}

const DeviceCaps& GetCaps() {
    return Detail::GetDeviceState().Caps;
}

VkInstance GetInstance() {
    return Detail::GetDeviceState().Instance;
}

VkPhysicalDevice GetPhysicalDevice() {
    return Detail::GetDeviceState().Physical;
}

VkDevice GetDevice() {
    return Detail::GetDeviceState().Device;
}

VkQueue GetQueue() {
    return Detail::GetDeviceState().Queue;
}

uint32_t GetQueueFamily() {
    return Detail::GetDeviceState().QueueFamily;
}

VkSurfaceKHR GetSurface() {
    return Detail::GetDeviceState().Surface;
}

SDL_Window* GetWindow() {
    return Detail::GetDeviceState().Window;
}

uint64_t GetValidationErrorCount() {
    auto& S = Detail::GetDeviceState();
    std::lock_guard Lock(S.ValidationMutex);
    return S.ValidationErrors;
}

uint64_t GetValidationWarningCount() {
    auto& S = Detail::GetDeviceState();
    std::lock_guard Lock(S.ValidationMutex);
    return S.ValidationWarnings;
}

std::string GetLastValidationError() {
    auto& S = Detail::GetDeviceState();
    std::lock_guard Lock(S.ValidationMutex);
    return S.LastValidationError;
}

void SetDebugName(VkObjectType Type, uint64_t Handle, const char* Name) {
    const auto& S = Detail::GetDeviceState();
    if (!S.DebugUtils || !vkSetDebugUtilsObjectNameEXT || Handle == 0u) return;
    VkDebugUtilsObjectNameInfoEXT Info{};
    Info.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_OBJECT_NAME_INFO_EXT;
    Info.objectType = Type;
    Info.objectHandle = Handle;
    Info.pObjectName = Name;
    vkSetDebugUtilsObjectNameEXT(S.Device, &Info);
}

} // namespace SplatPortEngine::Renderer::Vulkan
