#include "Backends/Vulkan/Resolution.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkHazardTracker.hpp"
#include "Backends/Vulkan/VkImages.hpp"
#include "Backends/Vulkan/VkShader.hpp"
#include "Backends/Vulkan/VkSync.hpp"

#include <algorithm>
#include <array>
#include <map>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

namespace TransferDetail {
constexpr const char* TransferVs =
    "#version 450\nvoid main(){vec2 p=vec2((gl_VertexIndex<<1)&2,gl_VertexIndex&2);gl_Position=vec4(p*2-1,0,1);}\n";
constexpr const char* TransferPs =
    "#version 450\nlayout(set=0,binding=0) uniform sampler2D source;layout(location=0) out vec4 value;"
    "layout(push_constant)uniform CopyScale{vec2 scale;}pc;"
    "void main(){value=vec4(texelFetch(source,ivec2(gl_FragCoord.xy*pc.scale),0).r,0,0,1);}\n";
constexpr const char* DepthTransferPs =
    "#version 450\nlayout(set=0,binding=0)uniform sampler2D source;"
    "layout(push_constant)uniform CopyScale{vec2 scale;}pc;"
    "void main(){gl_FragDepth=texelFetch(source,ivec2(gl_FragCoord.xy*pc.scale),0).r;}\n";

VkDescriptorSetLayout TransferSet{VK_NULL_HANDLE};
VkPipelineLayout TransferLayout{VK_NULL_HANDLE};
std::map<VkFormat, VkPipeline> TransferPipelines;
} // namespace TransferDetail

static VkPipeline EnsureTransferPipeline(VkFormat Format, bool DepthOut) {
    if (!TransferDetail::TransferLayout) {
        VkDescriptorSetLayoutBinding B{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT,
                                       nullptr};
        VkDescriptorSetLayoutCreateInfo Set{};
        Set.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
        Set.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_PUSH_DESCRIPTOR_BIT_KHR;
        Set.bindingCount = 1;
        Set.pBindings = &B;
        vkCreateDescriptorSetLayout(::SplatPortEngine::Renderer::Vulkan::GetDevice(), &Set, nullptr,
                                    &TransferDetail::TransferSet);
        const VkPushConstantRange Push{VK_SHADER_STAGE_FRAGMENT_BIT, 0, 8};
        VkPipelineLayoutCreateInfo Lay{};
        Lay.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
        Lay.setLayoutCount = 1;
        Lay.pSetLayouts = &TransferDetail::TransferSet;
        Lay.pushConstantRangeCount = 1;
        Lay.pPushConstantRanges = &Push;
        vkCreatePipelineLayout(::SplatPortEngine::Renderer::Vulkan::GetDevice(), &Lay, nullptr,
                               &TransferDetail::TransferLayout);
    }
    VkPipeline& Pipe = TransferDetail::TransferPipelines[Format];
    if (Pipe) return Pipe;

    VkPipelineShaderStageCreateInfo Stages[2]{};
    Stages[0].sType = Stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    Stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    Stages[0].module = ::SplatPortEngine::Renderer::Vulkan::GetOrCreateShaderModule(VK_SHADER_STAGE_VERTEX_BIT,
                                                                                    TransferDetail::TransferVs);
    Stages[0].pName = Stages[1].pName = "main";
    Stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    Stages[1].module = ::SplatPortEngine::Renderer::Vulkan::GetOrCreateShaderModule(
        VK_SHADER_STAGE_FRAGMENT_BIT, DepthOut ? TransferDetail::DepthTransferPs : TransferDetail::TransferPs);

    VkPipelineVertexInputStateCreateInfo Vi{};
    Vi.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    VkPipelineInputAssemblyStateCreateInfo Ia{};
    Ia.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    Ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo Vp{};
    Vp.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    Vp.viewportCount = Vp.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo Rs{};
    Rs.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    Rs.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo Ms{};
    Ms.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    Ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo Ds{};
    Ds.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    Ds.depthTestEnable = Ds.depthWriteEnable = DepthOut ? VK_TRUE : VK_FALSE;
    Ds.depthCompareOp = VK_COMPARE_OP_ALWAYS;
    VkPipelineColorBlendAttachmentState Att{};
    Att.colorWriteMask = 0xFu;
    VkPipelineColorBlendStateCreateInfo Cb{};
    Cb.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    Cb.attachmentCount = DepthOut ? 0u : 1u;
    Cb.pAttachments = &Att;
    constexpr VkDynamicState Dyn[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo Dy{};
    Dy.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    Dy.dynamicStateCount = 2;
    Dy.pDynamicStates = Dyn;
    VkPipelineRenderingCreateInfo Rn{};
    Rn.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    Rn.colorAttachmentCount = DepthOut ? 0u : 1u;
    Rn.pColorAttachmentFormats = DepthOut ? nullptr : &Format;
    Rn.depthAttachmentFormat = DepthOut ? Format : VK_FORMAT_UNDEFINED;
    VkGraphicsPipelineCreateInfo Pi{};
    Pi.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    Pi.pNext = &Rn;
    Pi.stageCount = 2;
    Pi.pStages = Stages;
    Pi.pVertexInputState = &Vi;
    Pi.pInputAssemblyState = &Ia;
    Pi.pViewportState = &Vp;
    Pi.pRasterizationState = &Rs;
    Pi.pMultisampleState = &Ms;
    Pi.pDepthStencilState = &Ds;
    Pi.pColorBlendState = &Cb;
    Pi.pDynamicState = &Dy;
    Pi.layout = TransferDetail::TransferLayout;
    if (Stages[0].module && Stages[1].module)
        vkCreateGraphicsPipelines(::SplatPortEngine::Renderer::Vulkan::GetDevice(),
                                  ::SplatPortEngine::Renderer::Vulkan::GetPipelineCache(), 1, &Pi, nullptr, &Pipe);
    return Pipe;
}

static bool DepthTransferPass(DepthTarget& Source, ::SplatPortEngine::Renderer::Vulkan::Image& Destination,
                              VkFormat Format, uint32_t GuestW, uint32_t GuestH, uint32_t W, uint32_t H, bool DepthOut,
                              uint32_t Level = 0, uint32_t Layer = 0) {
    const auto Usage = DepthOut ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT : VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    if (!(Destination.Desc.Usage & Usage)) return false;
    const VkPipeline Pipe = EnsureTransferPipeline(Format, DepthOut);
    if (!Pipe) return false;
    const uint32_t Tw = std::max(1u, Destination.Desc.Width >> Level);
    const uint32_t Th = std::max(1u, Destination.Desc.Height >> Level);
    const auto DstScale = std::array<float, 2>{float(Tw) / GuestW, float(Th) / GuestH};
    const auto SrcScale = Renderer::Gx2::ImageCoordinateScale(Source.Img, Source.Width, Source.Height);
    const uint32_t Nw = std::min(Tw, uint32_t(std::max(1.0f, float(W) * DstScale[0] + 0.5f)));
    const uint32_t Nh = std::min(Th, uint32_t(std::max(1.0f, float(H) * DstScale[1] + 0.5f)));
    const bool FullOverwrite = (Nw == Tw && Nh == Th);
    EndRendering();
    VkCommandBuffer Cb = ::SplatPortEngine::Renderer::Vulkan::GetCommandBuffer();
    ::SplatPortEngine::Renderer::Vulkan::SyncImageForRead(Source.Img, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                                                          VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    ::SplatPortEngine::Renderer::Vulkan::SyncImageForWrite(
        Destination,
        DepthOut ? (VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT)
                 : VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
        DepthOut ? (VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT)
                 : (VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT),
        FullOverwrite);
    ::SplatPortEngine::Renderer::Vulkan::ImageViewDesc Dv{};
    Dv.Type = VK_IMAGE_VIEW_TYPE_2D;
    Dv.Format = Format;
    Dv.Aspect = DepthOut ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
    Dv.BaseLevel = Level;
    Dv.BaseLayer = Layer;
    VkRenderingAttachmentInfo Att{};
    Att.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    Att.imageView = ::SplatPortEngine::Renderer::Vulkan::GetImageView(Destination, Dv);
    Att.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
    Att.loadOp = FullOverwrite ? VK_ATTACHMENT_LOAD_OP_DONT_CARE : VK_ATTACHMENT_LOAD_OP_LOAD;
    Att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    VkRenderingInfo Info{};
    Info.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    Info.renderArea = {{0, 0}, {Tw, Th}};
    Info.layerCount = 1;
    Info.colorAttachmentCount = DepthOut ? 0u : 1u;
    Info.pColorAttachments = DepthOut ? nullptr : &Att;
    Info.pDepthAttachment = DepthOut ? &Att : nullptr;
    vkCmdBeginRendering(Cb, &Info);
    vkCmdBindPipeline(Cb, VK_PIPELINE_BIND_POINT_GRAPHICS, Pipe);
    const VkViewport Vp{0.0f, 0.0f, float(Nw), float(Nh), 0.0f, 1.0f};
    const VkRect2D Sc{{0, 0}, {Nw, Nh}};
    vkCmdSetViewport(Cb, 0, 1, &Vp);
    vkCmdSetScissor(Cb, 0, 1, &Sc);
    const float CopyScale[2] = {SrcScale[0] / DstScale[0], SrcScale[1] / DstScale[1]};
    vkCmdPushConstants(Cb, TransferDetail::TransferLayout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, 8, CopyScale);
    ::SplatPortEngine::Renderer::Vulkan::ImageViewDesc Sv{};
    Sv.Type = VK_IMAGE_VIEW_TYPE_2D;
    Sv.Aspect = VK_IMAGE_ASPECT_DEPTH_BIT;
    TexParams Nearest{};
    Nearest.MinFilter = Nearest.MagFilter = VK_FILTER_NEAREST;
    Nearest.MaxLevel = 0;
    VkDescriptorImageInfo ImgInfo{TextureObjectSampler(Nearest, false, false),
                                  ::SplatPortEngine::Renderer::Vulkan::GetImageView(Source.Img, Sv),
                                  VK_IMAGE_LAYOUT_GENERAL};
    VkWriteDescriptorSet Wr{};
    Wr.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    Wr.descriptorCount = 1;
    Wr.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    Wr.pImageInfo = &ImgInfo;
    vkCmdPushDescriptorSetKHR(Cb, VK_PIPELINE_BIND_POINT_GRAPHICS, TransferDetail::TransferLayout, 0, 1, &Wr);
    vkCmdDraw(Cb, 3, 1, 0, 0);
    vkCmdEndRendering(Cb);
    ResetCommandTracking();
    ::SplatPortEngine::Renderer::Vulkan::NoteImageWriteStage(
        Destination,
        DepthOut ? (VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT)
                 : VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
        DepthOut ? VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT : VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
    return true;
}

bool DepthToColorPass(DepthTarget& Source, ColorTarget& Destination, uint32_t Width, uint32_t Height) {
    return DepthTransferPass(Source, Destination.Img, Destination.Fmt.Attachment, Destination.Width, Destination.Height,
                             Width, Height, false);
}

bool DepthToDepthPass(DepthTarget& Source, ::SplatPortEngine::Renderer::Vulkan::Image& Destination, uint32_t Level,
                      uint32_t Layer) {
    const uint32_t W = std::max(1u, Destination.Desc.Width >> Level);
    const uint32_t H = std::max(1u, Destination.Desc.Height >> Level);
    return DepthTransferPass(Source, Destination, Destination.Desc.Format, W, H, W, H, true, Level, Layer);
}

void ShutdownTransferPipelines() {
    const VkDevice Dev = ::SplatPortEngine::Renderer::Vulkan::GetDevice();
    if (Dev) {
        for (auto& [F, P] : TransferDetail::TransferPipelines) vkDestroyPipeline(Dev, P, nullptr);
        if (TransferDetail::TransferLayout) vkDestroyPipelineLayout(Dev, TransferDetail::TransferLayout, nullptr);
        if (TransferDetail::TransferSet) vkDestroyDescriptorSetLayout(Dev, TransferDetail::TransferSet, nullptr);
    }
    TransferDetail::TransferPipelines.clear();
    TransferDetail::TransferLayout = VK_NULL_HANDLE;
    TransferDetail::TransferSet = VK_NULL_HANDLE;
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
