#include "Backends/Vulkan/VkInternal.hpp"
#include "Backends/Vulkan/VkImages.hpp"
#include "Backends/Vulkan/VkShader.hpp"

#include <algorithm>
#include <unordered_map>

namespace SplatPortEngine::Renderer::Vulkan::Detail {

namespace VkPresentBlitDetail {

constexpr const char* PresentVs = R"(#version 450
layout(push_constant) uniform ScalePc { vec2 uvScale; } pc;
layout(location = 0) out vec2 vUv;
void main() {
    vec2 p = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2);
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
    vUv = p * pc.uvScale;
}
)";

constexpr const char* PresentPs = R"(#version 450
layout(set = 0, binding = 0) uniform sampler2D tex;
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 oColor;
void main() { oColor = texture(tex, vUv); }
)";

struct PresentBlitState {
    VkDescriptorSetLayout SetLayout{VK_NULL_HANDLE};
    VkPipelineLayout Layout{VK_NULL_HANDLE};
    std::unordered_map<VkFormat, VkPipeline> Pipelines;
};

PresentBlitState& GetPresentBlitState() {
    static PresentBlitState S;
    return S;
}

VkPipeline EnsurePresentPipeline(VkFormat TargetFormat) {
    const VkDevice Device = GetDevice();
    auto& S = GetPresentBlitState();
    if (!S.Layout) {
        VkDescriptorSetLayoutBinding B{0u, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1u, VK_SHADER_STAGE_FRAGMENT_BIT,
                                       nullptr};
        VkDescriptorSetLayoutCreateInfo SetInfo{};
        SetInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
        SetInfo.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_PUSH_DESCRIPTOR_BIT_KHR;
        SetInfo.bindingCount = 1u;
        SetInfo.pBindings = &B;
        if (vkCreateDescriptorSetLayout(Device, &SetInfo, nullptr, &S.SetLayout) != VK_SUCCESS) return VK_NULL_HANDLE;

        const VkPushConstantRange Push{VK_SHADER_STAGE_VERTEX_BIT, 0u, 8u};
        VkPipelineLayoutCreateInfo LayInfo{};
        LayInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
        LayInfo.setLayoutCount = 1u;
        LayInfo.pSetLayouts = &S.SetLayout;
        LayInfo.pushConstantRangeCount = 1u;
        LayInfo.pPushConstantRanges = &Push;
        if (vkCreatePipelineLayout(Device, &LayInfo, nullptr, &S.Layout) != VK_SUCCESS) return VK_NULL_HANDLE;
    }

    VkPipeline& Pipe = S.Pipelines[TargetFormat];
    if (Pipe != VK_NULL_HANDLE) return Pipe;

    const VkShaderModule Vs = GetOrCreateShaderModule(VK_SHADER_STAGE_VERTEX_BIT, PresentVs);
    const VkShaderModule Ps = GetOrCreateShaderModule(VK_SHADER_STAGE_FRAGMENT_BIT, PresentPs);
    if (Vs == VK_NULL_HANDLE || Ps == VK_NULL_HANDLE) return VK_NULL_HANDLE;

    VkPipelineShaderStageCreateInfo Stages[2]{};
    Stages[0].sType = Stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    Stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    Stages[0].module = Vs;
    Stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    Stages[1].module = Ps;
    Stages[0].pName = Stages[1].pName = "main";

    VkPipelineVertexInputStateCreateInfo Vi{};
    Vi.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    VkPipelineInputAssemblyStateCreateInfo Ia{};
    Ia.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    Ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo Vp{};
    Vp.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    Vp.viewportCount = Vp.scissorCount = 1u;
    VkPipelineRasterizationStateCreateInfo Rs{};
    Rs.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    Rs.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo Ms{};
    Ms.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    Ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineColorBlendAttachmentState Att{};
    Att.colorWriteMask = 0xFu;
    VkPipelineColorBlendStateCreateInfo Cb{};
    Cb.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    Cb.attachmentCount = 1u;
    Cb.pAttachments = &Att;
    constexpr VkDynamicState Dyn[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo Dy{};
    Dy.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    Dy.dynamicStateCount = 2u;
    Dy.pDynamicStates = Dyn;
    VkPipelineRenderingCreateInfo Rn{};
    Rn.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    Rn.colorAttachmentCount = 1u;
    Rn.pColorAttachmentFormats = &TargetFormat;

    VkGraphicsPipelineCreateInfo Pi{};
    Pi.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    Pi.pNext = &Rn;
    Pi.stageCount = 2u;
    Pi.pStages = Stages;
    Pi.pVertexInputState = &Vi;
    Pi.pInputAssemblyState = &Ia;
    Pi.pViewportState = &Vp;
    Pi.pRasterizationState = &Rs;
    Pi.pMultisampleState = &Ms;
    Pi.pColorBlendState = &Cb;
    Pi.pDynamicState = &Dy;
    Pi.layout = S.Layout;
    if (vkCreateGraphicsPipelines(Device, GetPipelineCache(), 1u, &Pi, nullptr, &Pipe) != VK_SUCCESS) {
        Pipe = VK_NULL_HANDLE;
    }
    return Pipe;
}

} // namespace VkPresentBlitDetail

using namespace VkPresentBlitDetail;

bool CanPresentDraw(const Image& Source) {
    if (!GetDeviceState().Caps.PushDescriptor || Source.Handle == VK_NULL_HANDLE) return false;
    if ((Source.Desc.Usage & VK_IMAGE_USAGE_SAMPLED_BIT) == 0u) return false;
    if (Source.Desc.Format == VK_FORMAT_R8G8B8A8_SRGB &&
        (Source.Desc.Flags & VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT) == 0u) {
        return false;
    }
    return true;
}

bool CanPresentDrawView() {
    return GetDeviceState().Caps.PushDescriptor;
}

bool TryPresentDrawView(VkCommandBuffer Cb, VkImageView TargetView, VkFormat TargetFormat, VkExtent2D Extent,
                        VkImageView SrcView, uint32_t SrcTexW, uint32_t SrcTexH, uint32_t Width, uint32_t Height,
                        bool KeepPassOpen) {
    if (!CanPresentDrawView() || SrcView == VK_NULL_HANDLE || TargetView == VK_NULL_HANDLE || Width == 0u ||
        Height == 0u) {
        return false;
    }
    const VkPipeline Pipe = EnsurePresentPipeline(TargetFormat);
    if (Pipe == VK_NULL_HANDLE) return false;

    VkSamplerCreateInfo SampInfo{};
    SampInfo.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    SampInfo.magFilter = VK_FILTER_LINEAR;
    SampInfo.minFilter = VK_FILTER_LINEAR;
    SampInfo.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    SampInfo.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    SampInfo.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    SampInfo.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    SampInfo.maxLod = VK_LOD_CLAMP_NONE;
    const VkSampler Samp = GetSampler(SampInfo);

    VkRenderingAttachmentInfo Color{};
    Color.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    Color.imageView = TargetView;
    Color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    Color.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    Color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    VkRenderingInfo Rendering{};
    Rendering.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    Rendering.renderArea = {{0, 0}, Extent};
    Rendering.layerCount = 1u;
    Rendering.colorAttachmentCount = 1u;
    Rendering.pColorAttachments = &Color;
    vkCmdBeginRendering(Cb, &Rendering);

    vkCmdBindPipeline(Cb, VK_PIPELINE_BIND_POINT_GRAPHICS, Pipe);
    const VkViewport Viewport{0.0f, 0.0f, float(Extent.width), float(Extent.height), 0.0f, 1.0f};
    const VkRect2D Scissor{{0, 0}, Extent};
    vkCmdSetViewport(Cb, 0u, 1u, &Viewport);
    vkCmdSetScissor(Cb, 0u, 1u, &Scissor);

    const float UvScale[2] = {float(Width) / float(std::max(1u, SrcTexW)),
                              float(Height) / float(std::max(1u, SrcTexH))};
    auto& S = GetPresentBlitState();
    vkCmdPushConstants(Cb, S.Layout, VK_SHADER_STAGE_VERTEX_BIT, 0u, sizeof(UvScale), UvScale);

    const VkDescriptorImageInfo ImgInfo{Samp, SrcView, VK_IMAGE_LAYOUT_GENERAL};
    VkWriteDescriptorSet Write{};
    Write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    Write.dstBinding = 0u;
    Write.descriptorCount = 1u;
    Write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    Write.pImageInfo = &ImgInfo;
    vkCmdPushDescriptorSetKHR(Cb, VK_PIPELINE_BIND_POINT_GRAPHICS, S.Layout, 0u, 1u, &Write);
    vkCmdDraw(Cb, 3u, 1u, 0u, 0u);
    if (!KeepPassOpen) vkCmdEndRendering(Cb);
    return true;
}

bool TryPresentDraw(VkCommandBuffer Cb, VkImageView TargetView, VkFormat TargetFormat, VkExtent2D Extent, Image& Source,
                    uint32_t Width, uint32_t Height, bool KeepPassOpen) {
    if (!CanPresentDraw(Source) || TargetView == VK_NULL_HANDLE || Width == 0u || Height == 0u) return false;
    ImageViewDesc ViewDesc{};
    ViewDesc.Type = VK_IMAGE_VIEW_TYPE_2D;
    ViewDesc.Format = (Source.Desc.Format == VK_FORMAT_R8G8B8A8_SRGB &&
                       (Source.Desc.Flags & VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT) != 0u)
                          ? VK_FORMAT_R8G8B8A8_UNORM
                          : Source.Desc.Format;
    ViewDesc.Aspect = VK_IMAGE_ASPECT_COLOR_BIT;
    const VkImageView SrcView = GetImageView(Source, ViewDesc);
    return TryPresentDrawView(Cb, TargetView, TargetFormat, Extent, SrcView, Source.Desc.Width, Source.Desc.Height,
                              Width, Height, KeepPassOpen);
}

void DestroyPresentBlit() {
    const VkDevice Device = GetDevice();
    auto& S = GetPresentBlitState();
    if (Device != VK_NULL_HANDLE) {
        for (auto& [Fmt, Pipe] : S.Pipelines) {
            if (Pipe != VK_NULL_HANDLE) vkDestroyPipeline(Device, Pipe, nullptr);
        }
        if (S.Layout != VK_NULL_HANDLE) vkDestroyPipelineLayout(Device, S.Layout, nullptr);
        if (S.SetLayout != VK_NULL_HANDLE) vkDestroyDescriptorSetLayout(Device, S.SetLayout, nullptr);
    }
    S.Pipelines.clear();
    S.Layout = VK_NULL_HANDLE;
    S.SetLayout = VK_NULL_HANDLE;
}

} // namespace SplatPortEngine::Renderer::Vulkan::Detail
