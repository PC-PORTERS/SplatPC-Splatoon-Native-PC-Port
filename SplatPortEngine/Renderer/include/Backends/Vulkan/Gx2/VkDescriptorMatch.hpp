#pragma once

#include "Backends/Vulkan/Gx2/RenderInternal.hpp"

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal::DescriptorPoolDetail {

struct BoundDescriptor {
    uint32_t Binding{0};
    VkDescriptorType Type{VK_DESCRIPTOR_TYPE_MAX_ENUM};
    VkDescriptorBufferInfo Buffer{};
    VkDescriptorImageInfo Image{};
};

inline bool IsSingleDescriptor(const VkWriteDescriptorSet& W) noexcept {
    return !W.pNext && !W.dstArrayElement && W.descriptorCount == 1u &&
           (W.descriptorType == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER ||
            W.descriptorType == VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER);
}

inline bool SameSingleDescriptorChecked(const VkWriteDescriptorSet& W, const BoundDescriptor& Old) noexcept {
    if (W.dstBinding != Old.Binding || W.descriptorType != Old.Type) return false;
    if (W.descriptorType == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER) {
        const auto& B = *W.pBufferInfo;
        return B.buffer == Old.Buffer.buffer && B.offset == Old.Buffer.offset && B.range == Old.Buffer.range;
    }
    const auto& I = *W.pImageInfo;
    return I.sampler == Old.Image.sampler && I.imageView == Old.Image.imageView &&
           I.imageLayout == Old.Image.imageLayout;
}

inline bool SameSingleDescriptor(const VkWriteDescriptorSet& W, const BoundDescriptor& Old) noexcept {
    return IsSingleDescriptor(W) && SameSingleDescriptorChecked(W, Old);
}

inline void SaveSingleDescriptor(const VkWriteDescriptorSet& W, BoundDescriptor& Out) noexcept {
    Out.Binding = W.dstBinding;
    Out.Type = W.descriptorType;
    if (W.descriptorType == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER)
        Out.Buffer = *W.pBufferInfo;
    else if (W.descriptorType == VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER)
        Out.Image = *W.pImageInfo;
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal::DescriptorPoolDetail
