#include "Backends/Vulkan/VkInternal.hpp"

#include <cstring>
#include <vector>

namespace SplatPortEngine::Renderer::Vulkan::Detail {

void QueryAndPrepareOptionalDeviceFeatures(const std::vector<VkExtensionProperties>& DevExts, bool HasSurface,
                                           std::vector<const char*>& Enable, OptionalDeviceFeatureChain& Chain,
                                           void**& Tail) {
    auto Want = [&](const char* Name) {
        const bool Ok = HasExtension(DevExts, Name);
        if (Ok) Enable.push_back(Name);
        return Ok;
    };
    auto ChainNode = [&](bool Cond, auto& Node) {
        if (!Cond) return;
        *Tail = &Node;
        Tail = &Node.pNext;
    };

    Chain.RobustnessExt = Want(VK_EXT_PIPELINE_ROBUSTNESS_EXTENSION_NAME);
    Chain.FeedbackLayoutExt = Want(VK_EXT_ATTACHMENT_FEEDBACK_LOOP_LAYOUT_EXTENSION_NAME);
    Chain.FeedbackDynExt =
        Chain.FeedbackLayoutExt && Want(VK_EXT_ATTACHMENT_FEEDBACK_LOOP_DYNAMIC_STATE_EXTENSION_NAME);
    Chain.DepthRangeExt = Want(VK_EXT_DEPTH_RANGE_UNRESTRICTED_EXTENSION_NAME);
    Chain.PresentWaitExt = HasSurface && HasExtension(DevExts, VK_KHR_PRESENT_ID_EXTENSION_NAME) &&
                           HasExtension(DevExts, VK_KHR_PRESENT_WAIT_EXTENSION_NAME);
    if (Chain.PresentWaitExt) {
        Enable.push_back(VK_KHR_PRESENT_ID_EXTENSION_NAME);
        Enable.push_back(VK_KHR_PRESENT_WAIT_EXTENSION_NAME);
    }

    Chain.Robustness.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PIPELINE_ROBUSTNESS_FEATURES_EXT;
    Chain.FeedbackLayout.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ATTACHMENT_FEEDBACK_LOOP_LAYOUT_FEATURES_EXT;
    Chain.FeedbackDyn.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ATTACHMENT_FEEDBACK_LOOP_DYNAMIC_STATE_FEATURES_EXT;
    Chain.PresentId.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR;
    Chain.PresentWait.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_WAIT_FEATURES_KHR;

    ChainNode(Chain.RobustnessExt, Chain.Robustness);
    ChainNode(Chain.FeedbackLayoutExt, Chain.FeedbackLayout);
    ChainNode(Chain.FeedbackDynExt, Chain.FeedbackDyn);
    ChainNode(Chain.PresentWaitExt, Chain.PresentId);
    ChainNode(Chain.PresentWaitExt, Chain.PresentWait);
}

void ApplyEnabledOptionalDeviceFeatures(OptionalDeviceFeatureChain& Chain, const VkPhysicalDeviceFeatures& Supported,
                                        const VkPhysicalDeviceVulkan13Features& SupportedV13,
                                        VkPhysicalDeviceFeatures& Enabled, VkPhysicalDeviceVulkan13Features& EnabledV13,
                                        void**& Tail, std::vector<const char*>& Enable, DeviceCaps& Caps) {
    auto DropExt = [&](const char* Name) {
        for (size_t I = 0; I < Enable.size(); ++I) {
            if (std::strcmp(Enable[I], Name) == 0) {
                Enable[I] = Enable.back();
                Enable.pop_back();
                return;
            }
        }
    };
    auto ChainNode = [&](auto& Node) {
        *Tail = &Node;
        Tail = &Node.pNext;
    };

    EnabledV13.pipelineCreationCacheControl = SupportedV13.pipelineCreationCacheControl;
    Caps.PipelineCreationCacheControl = SupportedV13.pipelineCreationCacheControl == VK_TRUE;

    if (Chain.RobustnessExt && Chain.Robustness.pipelineRobustness == VK_TRUE) {
        Enabled.robustBufferAccess = VK_FALSE;
        Chain.ERobustness.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PIPELINE_ROBUSTNESS_FEATURES_EXT;
        Chain.ERobustness.pipelineRobustness = VK_TRUE;
        ChainNode(Chain.ERobustness);
        Caps.PipelineRobustness = true;
    } else {
        if (Chain.RobustnessExt) DropExt(VK_EXT_PIPELINE_ROBUSTNESS_EXTENSION_NAME);
        Enabled.robustBufferAccess = Supported.robustBufferAccess;
        Caps.PipelineRobustness = false;
    }

    if (Chain.FeedbackLayoutExt && Chain.FeedbackLayout.attachmentFeedbackLoopLayout == VK_TRUE) {
        Chain.EFeedbackLayout.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ATTACHMENT_FEEDBACK_LOOP_LAYOUT_FEATURES_EXT;
        Chain.EFeedbackLayout.attachmentFeedbackLoopLayout = VK_TRUE;
        ChainNode(Chain.EFeedbackLayout);
        Caps.AttachmentFeedbackLoopLayout = true;

        if (Chain.FeedbackDynExt && Chain.FeedbackDyn.attachmentFeedbackLoopDynamicState == VK_TRUE) {
            Chain.EFeedbackDyn.sType =
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ATTACHMENT_FEEDBACK_LOOP_DYNAMIC_STATE_FEATURES_EXT;
            Chain.EFeedbackDyn.attachmentFeedbackLoopDynamicState = VK_TRUE;
            ChainNode(Chain.EFeedbackDyn);
            Caps.AttachmentFeedbackLoopDynamicState = true;
        } else if (Chain.FeedbackDynExt) {
            DropExt(VK_EXT_ATTACHMENT_FEEDBACK_LOOP_DYNAMIC_STATE_EXTENSION_NAME);
        }
    } else {
        if (Chain.FeedbackLayoutExt) DropExt(VK_EXT_ATTACHMENT_FEEDBACK_LOOP_LAYOUT_EXTENSION_NAME);
        if (Chain.FeedbackDynExt) DropExt(VK_EXT_ATTACHMENT_FEEDBACK_LOOP_DYNAMIC_STATE_EXTENSION_NAME);
    }

    Caps.DepthRangeUnrestricted = Chain.DepthRangeExt;

    if (Chain.PresentWaitExt && Chain.PresentId.presentId == VK_TRUE && Chain.PresentWait.presentWait == VK_TRUE) {
        Chain.EPresentId.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR;
        Chain.EPresentId.presentId = VK_TRUE;
        Chain.EPresentWait.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_WAIT_FEATURES_KHR;
        Chain.EPresentWait.presentWait = VK_TRUE;
        ChainNode(Chain.EPresentId);
        ChainNode(Chain.EPresentWait);
        Caps.PresentWait = true;
    } else if (Chain.PresentWaitExt) {
        DropExt(VK_KHR_PRESENT_ID_EXTENSION_NAME);
        DropExt(VK_KHR_PRESENT_WAIT_EXTENSION_NAME);
    }
}

} // namespace SplatPortEngine::Renderer::Vulkan::Detail
