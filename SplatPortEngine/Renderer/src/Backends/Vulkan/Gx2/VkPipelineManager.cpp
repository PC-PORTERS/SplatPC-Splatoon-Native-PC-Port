#include "Gx2/ShaderTranslator.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Utils.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkShader.hpp"

#include <algorithm>
#include <array>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

VkPipeline CreateGraphicsPipeline(Program& P, VkPrimitiveTopology Topology, const std::array<VkFormat, 8>& Colors,
                                  const std::array<VkPipelineColorBlendAttachmentState, 8>& Blend, VkFormat Depth,
                                  bool Stencil, uint32_t PsUintMask, uint32_t PsSintMask, uint32_t InputCount,
                                  const void* InputAttrsVoid, bool Xfb, const PipelineSwitches& Sw) {
    const auto* InputAttrs = static_cast<const VertexAttrSlot*>(InputAttrsVoid);
    VkPipelineShaderStageCreateInfo Stages[3]{};
    uint32_t StageCount = 0;
    auto AddStage = [&](VkShaderStageFlagBits S, VkShaderModule M) {
        Stages[StageCount].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        Stages[StageCount].stage = S;
        Stages[StageCount].module = M;
        Stages[StageCount++].pName = "main";
    };

    VkShaderModule Vs = Xfb && !P.Rect ? ::SplatPortEngine::Renderer::Vulkan::GetOrCreateShaderModule(
                                             VK_SHADER_STAGE_VERTEX_BIT, TransformVulkanCapturePosition(P.VsSource))
                                       : P.Vs;
    VkShaderModule Gs = Xfb && P.Rect ? ::SplatPortEngine::Renderer::Vulkan::GetOrCreateShaderModule(
                                            VK_SHADER_STAGE_GEOMETRY_BIT, TransformVulkanCapturePosition(P.GsSource))
                                      : P.Gs;
    if (!Vs || (P.Rect && !Gs)) return VK_NULL_HANDLE;
    AddStage(VK_SHADER_STAGE_VERTEX_BIT, Vs);
    if (P.Rect) AddStage(VK_SHADER_STAGE_GEOMETRY_BIT, Gs);
    if (!Sw.Discard) {
        const VkShaderModule Ps =
            (PsUintMask == 0u && PsSintMask == 0u)
                ? P.Ps
                : (!P.PsSource.empty() ? ::SplatPortEngine::Renderer::Vulkan::GetOrCreateShaderModule(
                                             VK_SHADER_STAGE_FRAGMENT_BIT,
                                             TransformVulkanIntegerOutputs(P.PsSource, PsUintMask, PsSintMask))
                                       : VK_NULL_HANDLE);
        if (!Ps) return VK_NULL_HANDLE;
        AddStage(VK_SHADER_STAGE_FRAGMENT_BIT, Ps);
    }

    constexpr uint32_t MaxInputs = 32;
    VkVertexInputBindingDescription Bindings[MaxInputs]{};
    VkVertexInputAttributeDescription Attrs[MaxInputs]{};
    VkVertexInputBindingDivisorDescriptionKHR Divisors[MaxInputs]{};
    uint32_t DivCount = 0;
    const uint32_t Count = std::min(InputCount, MaxInputs);
    for (uint32_t I = 0; I < Count; ++I) {
        const auto& A = InputAttrs[I];
        Bindings[I] = {I, A.Stride, A.Rate ? VK_VERTEX_INPUT_RATE_INSTANCE : VK_VERTEX_INPUT_RATE_VERTEX};
        Attrs[I] = {A.Location, I, A.Format, 0};
        if (A.Rate && A.Divisor != 1u && ::SplatPortEngine::Renderer::Vulkan::GetCaps().VertexDivisor)
            Divisors[DivCount++] = {I, A.Divisor};
    }

    VkPipelineVertexInputDivisorStateCreateInfoKHR DivState{};
    DivState.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_DIVISOR_STATE_CREATE_INFO_KHR;
    DivState.vertexBindingDivisorCount = DivCount;
    DivState.pVertexBindingDivisors = Divisors;

    VkPipelineVertexInputStateCreateInfo Vertex{};
    Vertex.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    Vertex.vertexBindingDescriptionCount = Count;
    Vertex.pVertexBindingDescriptions = Bindings;
    Vertex.vertexAttributeDescriptionCount = Count;
    Vertex.pVertexAttributeDescriptions = Attrs;
    if (DivCount) Vertex.pNext = &DivState;

    VkPipelineInputAssemblyStateCreateInfo Assembly{};
    Assembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    Assembly.topology = Topology;

    VkPipelineViewportDepthClipControlCreateInfoEXT DepthClip{};
    DepthClip.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_DEPTH_CLIP_CONTROL_CREATE_INFO_EXT;
    DepthClip.negativeOneToOne = Sw.HalfZ ? VK_FALSE : VK_TRUE;

    VkPipelineViewportStateCreateInfo Viewport{};
    Viewport.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    Viewport.viewportCount = Viewport.scissorCount = 1;
    if (::SplatPortEngine::Renderer::Vulkan::GetCaps().NegativeOneToOne) Viewport.pNext = &DepthClip;

    VkPipelineRasterizationDepthClipStateCreateInfoEXT ClipState{};
    ClipState.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_DEPTH_CLIP_STATE_CREATE_INFO_EXT;
    ClipState.depthClipEnable = Sw.ZClip ? VK_TRUE : VK_FALSE;

    VkPipelineRasterizationProvokingVertexStateCreateInfoEXT Provoking{};
    Provoking.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_PROVOKING_VERTEX_STATE_CREATE_INFO_EXT;
    Provoking.provokingVertexMode = VK_PROVOKING_VERTEX_MODE_LAST_VERTEX_EXT;

    VkPipelineRasterizationStateCreateInfo Raster{};
    Raster.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    Raster.polygonMode = VK_POLYGON_MODE_FILL;
    Raster.lineWidth = 1.0f;
    Raster.rasterizerDiscardEnable = Sw.Discard ? VK_TRUE : VK_FALSE;
    const void* Tail = nullptr;
    if (::SplatPortEngine::Renderer::Vulkan::GetCaps().DepthClamp) {
        if (::SplatPortEngine::Renderer::Vulkan::GetCaps().DepthClipEnable) {
            Raster.depthClampEnable = VK_TRUE;
            Tail = &ClipState;
        } else {
            Raster.depthClampEnable = Sw.ZClip ? VK_FALSE : VK_TRUE;
        }
    }
    Provoking.pNext = Tail;
    Raster.pNext = ::SplatPortEngine::Renderer::Vulkan::GetCaps().ProvokingVertexLast ? &Provoking : Tail;

    VkPipelineMultisampleStateCreateInfo Multi{};
    Multi.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    Multi.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo Ds{};
    Ds.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    VkPipelineColorBlendStateCreateInfo BlendState{};
    BlendState.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    if (Sw.LogicOp != 0xCCu && ::SplatPortEngine::Renderer::Vulkan::GetCaps().LogicOp) {
        BlendState.logicOpEnable = VK_TRUE;
        switch (Sw.LogicOp) {
        case 0x00u: BlendState.logicOp = VK_LOGIC_OP_CLEAR; break;
        case 0xEEu: BlendState.logicOp = VK_LOGIC_OP_OR; break;
        case 0xFFu: BlendState.logicOp = VK_LOGIC_OP_SET; break;
        default:
            BlendState.logicOpEnable = VK_FALSE;
            BlendState.logicOp = VK_LOGIC_OP_COPY;
            break;
        }
    } else {
        BlendState.logicOpEnable = VK_FALSE;
        BlendState.logicOp = VK_LOGIC_OP_COPY;
    }
    BlendState.attachmentCount = 8;
    BlendState.pAttachments = Blend.data();

    constexpr VkDynamicState DynStates[] = {VK_DYNAMIC_STATE_VIEWPORT,
                                            VK_DYNAMIC_STATE_SCISSOR,
                                            VK_DYNAMIC_STATE_CULL_MODE,
                                            VK_DYNAMIC_STATE_FRONT_FACE,
                                            VK_DYNAMIC_STATE_DEPTH_TEST_ENABLE,
                                            VK_DYNAMIC_STATE_DEPTH_WRITE_ENABLE,
                                            VK_DYNAMIC_STATE_DEPTH_COMPARE_OP,
                                            VK_DYNAMIC_STATE_STENCIL_TEST_ENABLE,
                                            VK_DYNAMIC_STATE_STENCIL_OP,
                                            VK_DYNAMIC_STATE_STENCIL_COMPARE_MASK,
                                            VK_DYNAMIC_STATE_STENCIL_WRITE_MASK,
                                            VK_DYNAMIC_STATE_STENCIL_REFERENCE,
                                            VK_DYNAMIC_STATE_DEPTH_BIAS,
                                            VK_DYNAMIC_STATE_DEPTH_BIAS_ENABLE,
                                            VK_DYNAMIC_STATE_PRIMITIVE_RESTART_ENABLE,
                                            VK_DYNAMIC_STATE_BLEND_CONSTANTS,
                                            VK_DYNAMIC_STATE_ATTACHMENT_FEEDBACK_LOOP_ENABLE_EXT};
    constexpr VkDynamicState DiscardStates[] = {VK_DYNAMIC_STATE_PRIMITIVE_RESTART_ENABLE};
    const auto& Caps = ::SplatPortEngine::Renderer::Vulkan::GetCaps();
    const uint32_t ActiveDynCount =
        Caps.AttachmentFeedbackLoopDynamicState ? uint32_t(std::size(DynStates)) : uint32_t(std::size(DynStates) - 1u);
    VkPipelineDynamicStateCreateInfo Dynamic{};
    Dynamic.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    Dynamic.dynamicStateCount = Sw.Discard ? 1u : ActiveDynCount;
    Dynamic.pDynamicStates = Sw.Discard ? DiscardStates : DynStates;

    VkPipelineRenderingCreateInfo Rendering{};
    Rendering.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    Rendering.colorAttachmentCount = Sw.Discard ? 0u : 8u;
    Rendering.pColorAttachmentFormats = Sw.Discard ? nullptr : Colors.data();
    Rendering.depthAttachmentFormat = Sw.Discard ? VK_FORMAT_UNDEFINED : Depth;
    Rendering.stencilAttachmentFormat = (!Sw.Discard && Stencil) ? Depth : VK_FORMAT_UNDEFINED;

    VkPipelineRobustnessCreateInfoEXT Robustness{};
    Robustness.sType = VK_STRUCTURE_TYPE_PIPELINE_ROBUSTNESS_CREATE_INFO_EXT;
    Robustness.storageBuffers = VK_PIPELINE_ROBUSTNESS_BUFFER_BEHAVIOR_DISABLED_EXT;
    Robustness.uniformBuffers = VK_PIPELINE_ROBUSTNESS_BUFFER_BEHAVIOR_DISABLED_EXT;
    Robustness.vertexInputs = VK_PIPELINE_ROBUSTNESS_BUFFER_BEHAVIOR_DEVICE_DEFAULT_EXT;
    Robustness.images = VK_PIPELINE_ROBUSTNESS_IMAGE_BEHAVIOR_DISABLED_EXT;
    if (Caps.PipelineRobustness) Rendering.pNext = &Robustness;

    VkGraphicsPipelineCreateInfo Info{};
    Info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    Info.pNext = &Rendering;
    Info.stageCount = StageCount;
    Info.pStages = Stages;
    Info.pVertexInputState = &Vertex;
    Info.pInputAssemblyState = &Assembly;
    Info.pViewportState = &Viewport;
    Info.pRasterizationState = &Raster;
    Info.pMultisampleState = Sw.Discard ? nullptr : &Multi;
    Info.pDepthStencilState = Sw.Discard ? nullptr : &Ds;
    Info.pColorBlendState = Sw.Discard ? nullptr : &BlendState;
    Info.pDynamicState = &Dynamic;
    Info.layout = P.Layout;

    VkPipeline Pipeline = VK_NULL_HANDLE;
    if (vkCreateGraphicsPipelines(::SplatPortEngine::Renderer::Vulkan::GetDevice(),
                                  ::SplatPortEngine::Renderer::Vulkan::GetPipelineCache(), 1, &Info, nullptr,
                                  &Pipeline) != VK_SUCCESS) {
        Utils::TraceLog(Utils::LogLevel::Error, "vk", "Pipeline creation failed for program %u\n", P.Id);
        return VK_NULL_HANDLE;
    }
    return Pipeline;
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
