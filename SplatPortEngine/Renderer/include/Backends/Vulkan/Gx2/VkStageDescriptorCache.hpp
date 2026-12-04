#pragma once

#include "Backends/Vulkan/Gx2/RenderInternal.hpp"

#include <cstdint>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

inline void AppendStageBufferWrite(StageDescriptors& D, VkBuffer Handle, VkDeviceSize Offset, VkDeviceSize Range,
                                   uint32_t Binding) {
    auto& Buf = D.Buffers[D.BufferCount++];
    Buf = {Handle, Offset, Range};
    auto& W = D.Writes[D.WriteCount++];
    W.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    W.pNext = nullptr;
    W.dstSet = VK_NULL_HANDLE;
    W.dstBinding = Binding;
    W.dstArrayElement = 0u;
    W.descriptorCount = 1u;
    W.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    W.pImageInfo = nullptr;
    W.pBufferInfo = &Buf;
    W.pTexelBufferView = nullptr;
}

inline void AppendStageImageWrite(StageDescriptors& D, VkSampler Sampler, VkImageView View, uint32_t Binding) {
    auto& Img = D.Images[D.ImageCount++];
    Img = {Sampler, View, VK_IMAGE_LAYOUT_GENERAL};
    auto& W = D.Writes[D.WriteCount++];
    W.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    W.pNext = nullptr;
    W.dstSet = VK_NULL_HANDLE;
    W.dstBinding = Binding;
    W.dstArrayElement = 0u;
    W.descriptorCount = 1u;
    W.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    W.pImageInfo = &Img;
    W.pBufferInfo = nullptr;
    W.pTexelBufferView = nullptr;
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
