#include "Log.hpp"
#include "ShaderCompiler.hpp"
#include "ShaderSources.hpp"
#include "Utils/Math.hpp"
#include "WeatherState.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <unordered_map>

namespace SplatPortEngine::Mods::Atmosphere {

static constexpr uint64_t ArenaLimitBytes = 0x50000000ull;

static bool IsGuestRangeValid(uint32_t Addr, uint32_t Size) {
    return Addr != 0u && Size != 0u && (uint64_t(Addr) + Size) <= ArenaLimitBytes;
}

static float ReadBeFloat(const uint8_t* Ptr) {
    const uint32_t Raw = (uint32_t(Ptr[0]) << 24) | (uint32_t(Ptr[1]) << 16) | (uint32_t(Ptr[2]) << 8) | Ptr[3];
    float Out = 0.0f;
    std::memcpy(&Out, &Raw, sizeof(Out));
    return Out;
}

static bool IsDomeVertexBuffer(const uint8_t* Mem, uint32_t Addr, uint32_t Size, uint32_t Stride) {
    struct DomeMru {
        uint64_t Key{UINT64_MAX};
        bool Dome{false};
    };
    static std::array<DomeMru, 64> Mru{};
    static std::unordered_map<uint64_t, bool> Cache;

    const uint64_t Key = (uint64_t(Addr) << 32) | Size;
    auto& Slot = Mru[((Addr >> 6) ^ Size) & 63u];
    if (Slot.Key == Key) return Slot.Dome;
    if (const auto It = Cache.find(Key); It != Cache.end()) {
        Slot = {Key, It->second};
        return It->second;
    }

    bool Dome = false;
    const uint32_t N = Stride ? (Size / Stride) : 0u;
    if (N >= 64u && IsGuestRangeValid(Addr, Size)) {
        double Sum = 0.0, Lo = 1e30, Hi = 0.0, YLo = 1e30, YHi = -1e30;
        uint32_t Used = 0u;
        const uint32_t Step = std::max(1u, N / 96u);
        for (uint32_t I = 0u; I < N; I += Step) {
            const uint8_t* V = Mem + Addr + I * Stride;
            const float X = ReadBeFloat(V);
            const float Y = ReadBeFloat(V + 4u);
            const float Z = ReadBeFloat(V + 8u);
            if (!std::isfinite(X) || !std::isfinite(Y) || !std::isfinite(Z)) {
                Used = 0u;
                break;
            }
            const double R = std::sqrt(double(X) * X + double(Y) * Y + double(Z) * Z);
            Sum += R;
            Lo = std::min(Lo, R);
            Hi = std::max(Hi, R);
            YLo = std::min(YLo, double(Y));
            YHi = std::max(YHi, double(Y));
            ++Used;
        }
        if (Used >= 32u) {
            const double Mean = Sum / Used;
            Dome = (Mean > 300.0 && (Hi - Lo) < 0.12 * Mean && (YHi - YLo) > 0.4 * Mean) ||
                   (Mean > 8000.0 && (YHi - YLo) > Mean);
        }
    }
    Cache.emplace(Key, Dome);
    Slot = {Key, Dome};
    return Dome;
}

VkPipeline GetOrCreateSkyPipeline(WeatherRuntimeState& State, const uint32_t* Colors, uint32_t DepthFormat,
                                  bool Stencil) {
    std::array<uint32_t, 10> Key{};
    for (size_t I = 0; I < 8u; ++I) Key[I] = Colors ? Colors[I] : 0u;
    Key[8] = DepthFormat;
    Key[9] = Stencil ? 1u : 0u;

    auto [Entry, Inserted] = State.Pipes.SkyPipelines.emplace(Key, VK_NULL_HANDLE);
    if (!Inserted) return Entry->second;

    const VkDevice Device = GetVkDevice();
    const VkShaderModule Vert = CompileGlslShaderModule(Device, VK_SHADER_STAGE_VERTEX_BIT,
                                                        std::string(Shaders::CommonGlsl) + Shaders::SkyVert);
    const VkShaderModule Frag = CompileGlslShaderModule(Device, VK_SHADER_STAGE_FRAGMENT_BIT,
                                                        std::string(Shaders::CommonGlsl) + Shaders::SkyFrag);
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

    VkPipelineDepthStencilStateCreateInfo DepthState{};
    DepthState.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    DepthState.depthTestEnable = DepthFormat != VK_FORMAT_UNDEFINED ? VK_TRUE : VK_FALSE;
    DepthState.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;

    VkPipelineColorBlendAttachmentState Blend[8]{};
    Blend[0].colorWriteMask =
        VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    VkPipelineColorBlendStateCreateInfo Blending{};
    Blending.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    Blending.attachmentCount = 8u;
    Blending.pAttachments = Blend;

    const VkDynamicState DynStates[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo Dynamic{};
    Dynamic.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    Dynamic.dynamicStateCount = 2u;
    Dynamic.pDynamicStates = DynStates;

    VkFormat ColorFormats[8]{};
    for (size_t I = 0; I < 8u; ++I) ColorFormats[I] = static_cast<VkFormat>(Key[I]);
    VkPipelineRenderingCreateInfo Rendering{};
    Rendering.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    Rendering.colorAttachmentCount = 8u;
    Rendering.pColorAttachmentFormats = ColorFormats;
    Rendering.depthAttachmentFormat = static_cast<VkFormat>(DepthFormat);
    Rendering.stencilAttachmentFormat = Stencil ? static_cast<VkFormat>(DepthFormat) : VK_FORMAT_UNDEFINED;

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
    Info.pDepthStencilState = &DepthState;
    Info.pColorBlendState = &Blending;
    Info.pDynamicState = &Dynamic;
    Info.layout = State.Pipes.Layout;

    if (vkCreateGraphicsPipelines(Device, VK_NULL_HANDLE, 1u, &Info, nullptr, &Entry->second) != VK_SUCCESS) {
        LogWarn("weather", "Sky pipeline unavailable");
        return VK_NULL_HANDLE;
    }
    return Entry->second;
}

bool TryDrawSkyReplacement(WeatherRuntimeState& State, const SplatModDrawInfo& Draw) {
    if (!State.Initialized || State.Failed || !Draw.mem || !Draw.command_buffer || Draw.count < 200u) return false;
    if (Draw.color_format != VK_FORMAT_B10G11R11_UFLOAT_PACK32 || Draw.depth_format == 0u || !Draw.attrib0_addr ||
        Draw.width < 640u || !State.StaticReady || !State.SkyViewReady ||
        State.Images.CloudDome.Handle == VK_NULL_HANDLE) {
        return false;
    }
    if (std::abs(double(Draw.width) * 9.0 - double(Draw.height) * 16.0) > 0.02 * double(Draw.height) * 16.0) {
        return false;
    }

    const SkyState Sky = EnvLightEngine::GetSkyState();
    if (!Sky.Active || Sky.PostOnly) return false;
    static const bool Anywhere = GetEnvFlag("SPLATPORT_SKY_ANYWHERE", true);
    if (Sky.Plaza) {
        if (Draw.count != 2280u || !Draw.depth_test || Draw.depth_range_min != 0.0f || Draw.depth_range_max != 1.0f ||
            Draw.attrib0_size != 7024u || Draw.attrib0_stride != 16u ||
            !IsGuestRangeValid(Draw.attrib0_addr, Draw.attrib0_size) ||
            !IsSkyMesh(MeshHash(Draw.mem + Draw.attrib0_addr, Draw.attrib0_size), Draw.attrib0_size,
                       Draw.attrib0_stride, Draw.count)) {
            return false;
        }
    } else if (!Anywhere || Draw.attrib0_stride < 12u || Draw.attrib0_stride > 64u ||
               !IsDomeVertexBuffer(Draw.mem, Draw.attrib0_addr, Draw.attrib0_size, Draw.attrib0_stride)) {
        return false;
    }

    CameraState Camera{};
    if (!FindCameraFromBlocks(Draw.mem, Draw.vs_uniform_addrs, Draw.vs_uniform_sizes, Camera)) return false;
    ApplyCameraDepthRange(Camera, Draw.depth_range_min, Draw.depth_range_max, Draw.depth_func);
    const VkPipeline Pipe = GetOrCreateSkyPipeline(State, Draw.color_formats, Draw.depth_format, Draw.has_stencil);
    if (Pipe == VK_NULL_HANDLE) return false;

    WeatherParams Params{};
    FillWeatherParams(Params, State, Camera, Sky, SettingsStore::Get(), Draw.width, Draw.height, false);
    const VkUploadSpan Uniform = AllocateUploadSpan(State.UploadRing, sizeof(WeatherParams), GetMinUboAlignment());
    if (!Uniform.Data) return false;
    std::memcpy(Uniform.Data, &Params, sizeof(Params));

    WeatherBind Bind{};
    Bind.Images[static_cast<uint32_t>(WeatherBinding::Transmittance)] = &State.Images.TransmittanceLut;
    Bind.Images[static_cast<uint32_t>(WeatherBinding::SkyView)] = &State.Images.SkyViewLut;
    Bind.Images[static_cast<uint32_t>(WeatherBinding::Detail)] = &State.Images.DetailNoise;
    Bind.Images[static_cast<uint32_t>(WeatherBinding::Dome)] = &State.Images.CloudDome;
    const VkDescriptorSet Set = BuildWeatherDescriptorSet(State, Bind, Uniform);
    if (Set == VK_NULL_HANDLE) return false;

    const VkCommandBuffer Cmd = reinterpret_cast<VkCommandBuffer>(Draw.command_buffer);
    const VkViewport Viewport{0.0f, 0.0f, static_cast<float>(Draw.width), static_cast<float>(Draw.height), 1.0f, 1.0f};
    const VkRect2D Scissor{{0, 0}, {Draw.width, Draw.height}};
    vkCmdBindPipeline(Cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, Pipe);
    vkCmdBindDescriptorSets(Cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, State.Pipes.Layout, 0u, 1u, &Set, 0u, nullptr);
    vkCmdSetViewport(Cmd, 0u, 1u, &Viewport);
    vkCmdSetScissor(Cmd, 0u, 1u, &Scissor);
    vkCmdDraw(Cmd, 3u, 1u, 0u, 0u);
    return true;
}

} // namespace SplatPortEngine::Mods::Atmosphere
