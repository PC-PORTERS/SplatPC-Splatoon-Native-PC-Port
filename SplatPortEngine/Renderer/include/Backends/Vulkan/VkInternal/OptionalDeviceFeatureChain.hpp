#pragma once

#include "Backends/Vulkan/VkInternalSync.hpp"

namespace SplatPortEngine::Renderer::Vulkan::Detail {

struct OptionalDeviceFeatureChain {
    bool RobustnessExt{false};
    bool FeedbackLayoutExt{false};
    bool FeedbackDynExt{false};
    bool DepthRangeExt{false};
    bool PresentWaitExt{false};

    VkPhysicalDevicePipelineRobustnessFeaturesEXT Robustness{};
    VkPhysicalDeviceAttachmentFeedbackLoopLayoutFeaturesEXT FeedbackLayout{};
    VkPhysicalDeviceAttachmentFeedbackLoopDynamicStateFeaturesEXT FeedbackDyn{};
    VkPhysicalDevicePresentIdFeaturesKHR PresentId{};
    VkPhysicalDevicePresentWaitFeaturesKHR PresentWait{};

    VkPhysicalDevicePipelineRobustnessFeaturesEXT ERobustness{};
    VkPhysicalDeviceAttachmentFeedbackLoopLayoutFeaturesEXT EFeedbackLayout{};
    VkPhysicalDeviceAttachmentFeedbackLoopDynamicStateFeaturesEXT EFeedbackDyn{};
    VkPhysicalDevicePresentIdFeaturesKHR EPresentId{};
    VkPhysicalDevicePresentWaitFeaturesKHR EPresentWait{};
};

} // namespace SplatPortEngine::Renderer::Vulkan::Detail
