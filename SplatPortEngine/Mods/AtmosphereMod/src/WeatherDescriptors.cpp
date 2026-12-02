#include "ShaderCompiler.hpp"
#include "ShaderSources.hpp"
#include "WeatherState.hpp"

namespace SplatPortEngine::Mods::Atmosphere {

static bool IsStorageBinding(uint32_t Index) {
    return Index == static_cast<uint32_t>(WeatherBinding::Out2D) ||
           Index == static_cast<uint32_t>(WeatherBinding::Out3D) ||
           Index == static_cast<uint32_t>(WeatherBinding::DomeImage);
}

void BeginDescriptorPoolFrame(WeatherRuntimeState& State) {
    State.Pipes.PoolCursor = (State.Pipes.PoolCursor + 1u) % WeatherPipelineSet::PoolCount;
    const VkDescriptorPool Pool = State.Pipes.Pools[State.Pipes.PoolCursor];
    if (Pool != VK_NULL_HANDLE) vkResetDescriptorPool(GetVkDevice(), Pool, 0u);
}

VkDescriptorSet BuildWeatherDescriptorSet(WeatherRuntimeState& State, const WeatherBind& Bind,
                                          const VkUploadSpan& Uniform) {
    const VkDescriptorPool Pool = State.Pipes.Pools[State.Pipes.PoolCursor];
    if (!Pool) return VK_NULL_HANDLE;

    VkDescriptorSetAllocateInfo Alloc{};
    Alloc.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    Alloc.descriptorPool = Pool;
    Alloc.descriptorSetCount = 1u;
    Alloc.pSetLayouts = &State.Pipes.SetLayout;
    VkDescriptorSet Set = VK_NULL_HANDLE;
    if (vkAllocateDescriptorSets(GetVkDevice(), &Alloc, &Set) != VK_SUCCESS) return VK_NULL_HANDLE;

    constexpr uint32_t Count = static_cast<uint32_t>(WeatherBinding::Count);
    VkDescriptorImageInfo ImageInfos[Count]{};
    VkDescriptorBufferInfo BufferInfo{Uniform.Buffer, Uniform.Offset, sizeof(WeatherParams)};
    VkWriteDescriptorSet Writes[Count]{};

    for (uint32_t I = 0; I < Count; ++I) {
        Writes[I].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        Writes[I].dstSet = Set;
        Writes[I].dstBinding = I;
        Writes[I].descriptorCount = 1u;

        if (I == static_cast<uint32_t>(WeatherBinding::Uniform)) {
            Writes[I].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
            Writes[I].pBufferInfo = &BufferInfo;
            continue;
        }

        const bool Storage = IsStorageBinding(I);
        const bool Volume = I == static_cast<uint32_t>(WeatherBinding::Shape) ||
                            I == static_cast<uint32_t>(WeatherBinding::Detail) ||
                            I == static_cast<uint32_t>(WeatherBinding::Out3D);

        VkImageView View = VK_NULL_HANDLE;
        if (I == static_cast<uint32_t>(WeatherBinding::Depth) && Bind.ExternalDepthView != VK_NULL_HANDLE) {
            View = Bind.ExternalDepthView;
        } else if (I == static_cast<uint32_t>(WeatherBinding::Color) && Bind.ExternalColorView != VK_NULL_HANDLE) {
            View = Bind.ExternalColorView;
        } else {
            const VkImageResource* Img = Bind.Images[I];
            if (!Img || Img->View == VK_NULL_HANDLE) {
                Img = Storage ? (Volume ? &State.Images.DummyStorage3D : &State.Images.DummyStorage2D)
                              : (Volume ? &State.Images.Dummy3D : &State.Images.Dummy2D);
            }
            View = Img->View;
        }

        const VkSampler Sampler =
            (I == static_cast<uint32_t>(WeatherBinding::Shape) || I == static_cast<uint32_t>(WeatherBinding::Detail))
                ? State.Pipes.SamplerRepeat
            : (I == static_cast<uint32_t>(WeatherBinding::Dome)) ? State.Pipes.SamplerDome
            : (I == static_cast<uint32_t>(WeatherBinding::Depth) || I == static_cast<uint32_t>(WeatherBinding::Cover))
                ? State.Pipes.SamplerNearest
                : State.Pipes.SamplerLinear;

        ImageInfos[I] = {Storage ? VK_NULL_HANDLE : Sampler, View, VK_IMAGE_LAYOUT_GENERAL};
        Writes[I].descriptorType =
            Storage ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        Writes[I].pImageInfo = &ImageInfos[I];
    }

    vkUpdateDescriptorSets(GetVkDevice(), Count, Writes, 0u, nullptr);
    return Set;
}

VkPipeline GetOrCreateRainPipeline(WeatherRuntimeState& State, VkFormat Format) {
    auto [Entry, Inserted] = State.Pipes.RainPipelines.emplace(Format, VK_NULL_HANDLE);
    if (!Inserted) return Entry->second;

    const VkDevice Device = GetVkDevice();
    const VkShaderModule Vert = CompileGlslShaderModule(Device, VK_SHADER_STAGE_VERTEX_BIT,
                                                        std::string(Shaders::CommonGlsl) + Shaders::RainVert);
    const VkShaderModule Frag = CompileGlslShaderModule(Device, VK_SHADER_STAGE_FRAGMENT_BIT,
                                                        std::string(Shaders::CommonGlsl) + Shaders::RainFrag);
    if (!Vert || !Frag) return VK_NULL_HANDLE;
    State.Pipes.OwnedModules.push_back(Vert);
    State.Pipes.OwnedModules.push_back(Frag);

    VkPipelineShaderStageCreateInfo Stages[2]{};
    Stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    Stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    Stages[0].module = Vert;
    Stages[0].pName = "main";
    Stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    Stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    Stages[1].module = Frag;
    Stages[1].pName = "main";

    VkPipelineVertexInputStateCreateInfo Input{};
    Input.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    VkPipelineInputAssemblyStateCreateInfo Assembly{};
    Assembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    Assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo Viewport{};
    Viewport.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    Viewport.viewportCount = Viewport.scissorCount = 1u;
    VkPipelineRasterizationStateCreateInfo Raster{};
    Raster.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    Raster.polygonMode = VK_POLYGON_MODE_FILL;
    Raster.cullMode = VK_CULL_MODE_NONE;
    Raster.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo Samples{};
    Samples.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    Samples.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo Depth{};
    Depth.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;

    VkPipelineColorBlendAttachmentState Blend{};
    Blend.blendEnable = VK_TRUE;
    Blend.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
    Blend.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    Blend.colorBlendOp = VK_BLEND_OP_ADD;
    Blend.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
    Blend.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    Blend.alphaBlendOp = VK_BLEND_OP_ADD;
    Blend.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT;
    VkPipelineColorBlendStateCreateInfo Blending{};
    Blending.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    Blending.attachmentCount = 1u;
    Blending.pAttachments = &Blend;

    const VkDynamicState DynStates[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo Dynamic{};
    Dynamic.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    Dynamic.dynamicStateCount = 2u;
    Dynamic.pDynamicStates = DynStates;

    VkPipelineRenderingCreateInfo Rendering{};
    Rendering.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    Rendering.colorAttachmentCount = 1u;
    Rendering.pColorAttachmentFormats = &Format;

    VkGraphicsPipelineCreateInfo Info{};
    Info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    Info.pNext = &Rendering;
    Info.stageCount = 2u;
    Info.pStages = Stages;
    Info.pVertexInputState = &Input;
    Info.pInputAssemblyState = &Assembly;
    Info.pViewportState = &Viewport;
    Info.pRasterizationState = &Raster;
    Info.pMultisampleState = &Samples;
    Info.pDepthStencilState = &Depth;
    Info.pColorBlendState = &Blending;
    Info.pDynamicState = &Dynamic;
    Info.layout = State.Pipes.Layout;
    vkCreateGraphicsPipelines(Device, VK_NULL_HANDLE, 1u, &Info, nullptr, &Entry->second);
    return Entry->second;
}

VkImageView GetOrCreateExternalView(WeatherRuntimeState& State, VkImage Image, VkFormat Format,
                                    VkImageAspectFlags Aspect) {
    const uint64_t Key = reinterpret_cast<uintptr_t>(Image) ^ (uint64_t(Format) << 40) ^ (uint64_t(Aspect) << 52);
    auto It = State.ExternalViews.find(Key);
    if (It != State.ExternalViews.end()) return It->second;

    VkImageViewCreateInfo Info{};
    Info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    Info.image = Image;
    Info.viewType = VK_IMAGE_VIEW_TYPE_2D;
    Info.format = Format;
    Info.subresourceRange = {Aspect, 0u, 1u, 0u, 1u};
    VkImageView View = VK_NULL_HANDLE;
    if (vkCreateImageView(GetVkDevice(), &Info, nullptr, &View) != VK_SUCCESS) return VK_NULL_HANDLE;
    State.ExternalViews.emplace(Key, View);
    return View;
}

} // namespace SplatPortEngine::Mods::Atmosphere
