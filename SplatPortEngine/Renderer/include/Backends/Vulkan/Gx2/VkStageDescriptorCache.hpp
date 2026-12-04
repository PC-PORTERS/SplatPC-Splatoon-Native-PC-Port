#pragma once

#include "Backends/Vulkan/Gx2/RenderInternal.hpp"

#include <cstdint>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

inline void AppendStageBufferWrite(StageDescriptors& D, VkBuffer Handle, VkDeviceSize Offset, VkDeviceSize Range,
                                   uint32_t Binding) {
    auto& Buf = D.Buffers[D.BufferCount++];
    Buf = {Handle, Offset, Range};
    auto& W = D.Writes[D.WriteCount++];
    W = {};
    W.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    W.dstBinding = Binding;
    W.descriptorCount = 1u;
    W.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    W.pBufferInfo = &Buf;
}

inline void AppendStageImageWrite(StageDescriptors& D, VkSampler Sampler, VkImageView View, uint32_t Binding) {
    auto& Img = D.Images[D.ImageCount++];
    Img = {Sampler, View, VK_IMAGE_LAYOUT_GENERAL};
    auto& W = D.Writes[D.WriteCount++];
    W = {};
    W.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    W.dstBinding = Binding;
    W.descriptorCount = 1u;
    W.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    W.pImageInfo = &Img;
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
