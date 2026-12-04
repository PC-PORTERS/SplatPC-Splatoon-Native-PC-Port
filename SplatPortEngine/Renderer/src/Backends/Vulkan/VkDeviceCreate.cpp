#include "Backends/Vulkan/VkInternal.hpp"
#include "Utils.hpp"

#include <vector>

namespace SplatPortEngine::Renderer::Vulkan::Detail {

bool CreateLogicalDeviceForSelectedGpu(DeviceState& S, bool NativeDepth) {
    VkPhysicalDeviceProperties Props{};
    vkGetPhysicalDeviceProperties(S.Physical, &Props);
    S.Caps.ApiVersion = Props.apiVersion;
    S.Caps.DeviceName = Props.deviceName;
    S.Caps.Limits = Props.limits;
    vkGetPhysicalDeviceMemoryProperties(S.Physical, &S.MemoryProps);

    uint32_t Count = 0u;
    vkEnumerateDeviceExtensionProperties(S.Physical, nullptr, &Count, nullptr);
    std::vector<VkExtensionProperties> DevExts(Count);
    vkEnumerateDeviceExtensionProperties(S.Physical, nullptr, &Count, DevExts.data());

    std::vector<const char*> Enable;
    if (S.Surface != VK_NULL_HANDLE) Enable.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
    auto Want = [&](const char* Name) {
        const bool Ok = HasExtension(DevExts, Name);
        if (Ok) Enable.push_back(Name);
        return Ok;
    };
    const bool PushExt = Want(VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME);
    const bool BorderExt = Want(VK_EXT_CUSTOM_BORDER_COLOR_EXTENSION_NAME);
    const bool RestartExt = Want(VK_EXT_PRIMITIVE_TOPOLOGY_LIST_RESTART_EXTENSION_NAME);
    const bool XfbExt = Want(VK_EXT_TRANSFORM_FEEDBACK_EXTENSION_NAME);
    const bool DepthClipExt = Want(VK_EXT_DEPTH_CLIP_CONTROL_EXTENSION_NAME);
    const bool ProvokingExt = Want(VK_EXT_PROVOKING_VERTEX_EXTENSION_NAME);
    const bool ClipEnableExt = Want(VK_EXT_DEPTH_CLIP_ENABLE_EXTENSION_NAME);
    const bool DivisorKhr = Want(VK_KHR_VERTEX_ATTRIBUTE_DIVISOR_EXTENSION_NAME);
    const bool DivisorExt = !DivisorKhr && Want(VK_EXT_VERTEX_ATTRIBUTE_DIVISOR_EXTENSION_NAME);

    VkPhysicalDeviceCustomBorderColorFeaturesEXT Border{};
    Border.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_CUSTOM_BORDER_COLOR_FEATURES_EXT;
    VkPhysicalDevicePrimitiveTopologyListRestartFeaturesEXT Restart{};
    Restart.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRIMITIVE_TOPOLOGY_LIST_RESTART_FEATURES_EXT;
    VkPhysicalDeviceTransformFeedbackFeaturesEXT Xfb{};
    Xfb.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TRANSFORM_FEEDBACK_FEATURES_EXT;
    VkPhysicalDeviceDepthClipControlFeaturesEXT DepthClip{};
    DepthClip.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DEPTH_CLIP_CONTROL_FEATURES_EXT;
    VkPhysicalDeviceVertexAttributeDivisorFeaturesKHR Divisor{};
    Divisor.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VERTEX_ATTRIBUTE_DIVISOR_FEATURES_KHR;
    VkPhysicalDeviceProvokingVertexFeaturesEXT Provoking{};
    Provoking.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROVOKING_VERTEX_FEATURES_EXT;
    VkPhysicalDeviceDepthClipEnableFeaturesEXT ClipEnable{};
    ClipEnable.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DEPTH_CLIP_ENABLE_FEATURES_EXT;

    VkPhysicalDeviceVulkan13Features F13{};
    F13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
    VkPhysicalDeviceVulkan12Features F12{};
    F12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
    VkPhysicalDeviceVulkan11Features F11{};
    F11.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES;
    VkPhysicalDeviceFeatures2 F2{};
    F2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
    F2.pNext = &F11;
    F11.pNext = &F12;
    F12.pNext = &F13;
    void** Tail = &F13.pNext;
    auto ChainNode = [&](bool Cond, auto& Node) {
        if (!Cond) return;
        *Tail = &Node;
        Tail = &Node.pNext;
    };
    ChainNode(BorderExt, Border);
    ChainNode(RestartExt, Restart);
    ChainNode(XfbExt, Xfb);
    ChainNode(DepthClipExt, DepthClip);
    ChainNode(DivisorKhr || DivisorExt, Divisor);
    ChainNode(ProvokingExt, Provoking);
    ChainNode(ClipEnableExt, ClipEnable);
    OptionalDeviceFeatureChain OptChain{};
    QueryAndPrepareOptionalDeviceFeatures(DevExts, S.Surface != VK_NULL_HANDLE, Enable, OptChain, Tail);
    vkGetPhysicalDeviceFeatures2(S.Physical, &F2);

    if (const char* Missing = FindMissingRequiredFeature(F2.features, F12, F13)) {
        Utils::TraceLog(Utils::LogLevel::Fatal, "vk", "Missing required Vulkan feature: %s", Missing);
        return false;
    }

    VkPhysicalDeviceFeatures2 E2{};
    E2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
    VkPhysicalDeviceVulkan11Features E11{};
    E11.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES;
    VkPhysicalDeviceVulkan12Features E12{};
    E12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
    VkPhysicalDeviceVulkan13Features E13{};
    E13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
    E2.pNext = &E11;
    E11.pNext = &E12;
    E12.pNext = &E13;
    E13.dynamicRendering = VK_TRUE;
    E13.synchronization2 = VK_TRUE;
    E13.shaderDemoteToHelperInvocation = VK_TRUE;
    E12.timelineSemaphore = VK_TRUE;
    E12.hostQueryReset = VK_TRUE;
    E12.samplerMirrorClampToEdge = F12.samplerMirrorClampToEdge;
    E2.features.geometryShader = VK_TRUE;
    E2.features.independentBlend = VK_TRUE;
    E2.features.textureCompressionBC = VK_TRUE;
    E2.features.imageCubeArray = VK_TRUE;
    E2.features.largePoints = VK_TRUE;
    E2.features.samplerAnisotropy = F2.features.samplerAnisotropy;
    E2.features.depthBiasClamp = F2.features.depthBiasClamp;
    E2.features.depthClamp = F2.features.depthClamp;
    E2.features.occlusionQueryPrecise = F2.features.occlusionQueryPrecise;
    E2.features.robustBufferAccess = F2.features.robustBufferAccess;
    E2.features.vertexPipelineStoresAndAtomics = F2.features.vertexPipelineStoresAndAtomics;
    E2.features.fragmentStoresAndAtomics = F2.features.fragmentStoresAndAtomics;
    E2.features.shaderImageGatherExtended = F2.features.shaderImageGatherExtended;
    E2.features.dualSrcBlend = F2.features.dualSrcBlend;
    E2.features.logicOp = F2.features.logicOp;

    Tail = &E13.pNext;
    VkPhysicalDeviceCustomBorderColorFeaturesEXT EBorder{};
    EBorder.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_CUSTOM_BORDER_COLOR_FEATURES_EXT;
    VkPhysicalDevicePrimitiveTopologyListRestartFeaturesEXT ERestart{};
    ERestart.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRIMITIVE_TOPOLOGY_LIST_RESTART_FEATURES_EXT;
    VkPhysicalDeviceTransformFeedbackFeaturesEXT EXfb{};
    EXfb.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TRANSFORM_FEEDBACK_FEATURES_EXT;
    VkPhysicalDeviceDepthClipControlFeaturesEXT EDepthClip{};
    EDepthClip.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DEPTH_CLIP_CONTROL_FEATURES_EXT;
    VkPhysicalDeviceVertexAttributeDivisorFeaturesKHR EDivisor{};
    EDivisor.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VERTEX_ATTRIBUTE_DIVISOR_FEATURES_KHR;
    VkPhysicalDeviceProvokingVertexFeaturesEXT EProvoking{};
    EProvoking.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROVOKING_VERTEX_FEATURES_EXT;
    VkPhysicalDeviceDepthClipEnableFeaturesEXT EClipEnable{};
    EClipEnable.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DEPTH_CLIP_ENABLE_FEATURES_EXT;

    if (BorderExt && Border.customBorderColors) {
        EBorder.customBorderColors = VK_TRUE;
        EBorder.customBorderColorWithoutFormat = Border.customBorderColorWithoutFormat;
        ChainNode(true, EBorder);
    }
    if (RestartExt && Restart.primitiveTopologyListRestart) {
        ERestart.primitiveTopologyListRestart = VK_TRUE;
        ChainNode(true, ERestart);
    }
    if (XfbExt && Xfb.transformFeedback) {
        EXfb.transformFeedback = VK_TRUE;
        ChainNode(true, EXfb);
    }
    if (NativeDepth && DepthClipExt && DepthClip.depthClipControl) {
        EDepthClip.depthClipControl = VK_TRUE;
        ChainNode(true, EDepthClip);
    }
    if ((DivisorKhr || DivisorExt) && Divisor.vertexAttributeInstanceRateDivisor) {
        EDivisor.vertexAttributeInstanceRateDivisor = VK_TRUE;
        EDivisor.vertexAttributeInstanceRateZeroDivisor = Divisor.vertexAttributeInstanceRateZeroDivisor;
        ChainNode(true, EDivisor);
    }
    if (ProvokingExt && Provoking.provokingVertexLast) {
        EProvoking.provokingVertexLast = VK_TRUE;
        ChainNode(true, EProvoking);
    }
    if (ClipEnableExt && ClipEnable.depthClipEnable) {
        EClipEnable.depthClipEnable = VK_TRUE;
        ChainNode(true, EClipEnable);
    }
    ApplyEnabledOptionalDeviceFeatures(OptChain, F2.features, F13, E2.features, E13, Tail, Enable, S.Caps);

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

    S.Caps.PushDescriptor = PushExt;
    if (PushExt) {
        VkPhysicalDevicePushDescriptorPropertiesKHR PushProps{};
        PushProps.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PUSH_DESCRIPTOR_PROPERTIES_KHR;
        VkPhysicalDeviceProperties2 P2{};
        P2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
        P2.pNext = &PushProps;
        vkGetPhysicalDeviceProperties2(S.Physical, &P2);
        S.Caps.MaxPushDescriptors = PushProps.maxPushDescriptors;
    }
    S.Caps.NegativeOneToOne = EDepthClip.depthClipControl != 0;
    S.Caps.ProvokingVertexLast = EProvoking.provokingVertexLast != 0;
    S.Caps.DepthClamp = E2.features.depthClamp != 0;
    S.Caps.DepthClipEnable = EClipEnable.depthClipEnable != 0;
    S.Caps.CustomBorderColor = EBorder.customBorderColors != 0;
    S.Caps.ListRestart = ERestart.primitiveTopologyListRestart != 0;
    S.Caps.TransformFeedback = EXfb.transformFeedback != 0;
    S.Caps.VertexDivisor = EDivisor.vertexAttributeInstanceRateDivisor != 0;
    S.Caps.VertexDivisorZero = EDivisor.vertexAttributeInstanceRateZeroDivisor != 0;
    S.Caps.MirrorClampToEdge = E12.samplerMirrorClampToEdge != 0;
    S.Caps.Anisotropy = E2.features.samplerAnisotropy != 0;
    S.Caps.MaxAnisotropy = Props.limits.maxSamplerAnisotropy;
    S.Caps.DepthBiasClamp = E2.features.depthBiasClamp != 0;
    S.Caps.PreciseOcclusion = E2.features.occlusionQueryPrecise != 0;
    S.Caps.GeometryShader = true;
    S.Caps.ImageCubeArray = true;
    S.Caps.RobustBufferAccess = E2.features.robustBufferAccess != 0;
    S.Caps.LogicOp = E2.features.logicOp != 0;
    uint32_t Families = 0u;
    vkGetPhysicalDeviceQueueFamilyProperties(S.Physical, &Families, nullptr);
    std::vector<VkQueueFamilyProperties> FamilyProps(Families);
    vkGetPhysicalDeviceQueueFamilyProperties(S.Physical, &Families, FamilyProps.data());
    if (S.QueueFamily < FamilyProps.size()) {
        S.Caps.TimestampValidBits = FamilyProps[S.QueueFamily].timestampValidBits;
    }
    return true;
}

} // namespace SplatPortEngine::Renderer::Vulkan::Detail
