#include "Log.hpp"
#include "ShaderCompiler.hpp"
#include "ShaderSources.hpp"
#include "WeatherState.hpp"

namespace SplatPortEngine::Mods::Atmosphere {

static bool IsStorageBinding(uint32_t Index) {
    return Index == static_cast<uint32_t>(WeatherBinding::Out2D) ||
           Index == static_cast<uint32_t>(WeatherBinding::Out3D) ||
           Index == static_cast<uint32_t>(WeatherBinding::DomeImage);
}

static bool FailPipeline(WeatherRuntimeState& State, const char* What) {
    State.Failed = true;
    LogWarn("weather", "%s unavailable; atmosphere post-process disabled", What);
    return false;
}

static VkPipeline CreateComputePipeline(WeatherRuntimeState& State, const std::string& Body) {
    const VkDevice Device = GetVkDevice();
    const VkShaderModule Module =
        CompileGlslShaderModule(Device, VK_SHADER_STAGE_COMPUTE_BIT, std::string(Shaders::CommonGlsl) + Body);
    if (!Module) return VK_NULL_HANDLE;
    State.Pipes.OwnedModules.push_back(Module);

    VkComputePipelineCreateInfo Info{};
    Info.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
    Info.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    Info.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
    Info.stage.module = Module;
    Info.stage.pName = "main";
    Info.layout = State.Pipes.Layout;

    VkPipeline Pipeline = VK_NULL_HANDLE;
    if (vkCreateComputePipelines(Device, VK_NULL_HANDLE, 1u, &Info, nullptr, &Pipeline) != VK_SUCCESS) {
        return VK_NULL_HANDLE;
    }
    return Pipeline;
}

bool PrepareWeatherPipelines(WeatherRuntimeState& State) {
    if (State.Failed) return false;
    if (State.Pipes.Composite != VK_NULL_HANDLE) return true;

    const VkDevice Device = GetVkDevice();
    if (!Device) return false;

    if (!FormatSupports(VK_FORMAT_R16G16B16A16_SFLOAT,
                        VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
                            VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT | VK_FORMAT_FEATURE_BLIT_SRC_BIT |
                            VK_FORMAT_FEATURE_BLIT_DST_BIT)) {
        return FailPipeline(State, "RGBA16F storage/blit format");
    }

    constexpr uint32_t Count = static_cast<uint32_t>(WeatherBinding::Count);
    VkDescriptorSetLayoutBinding Bindings[Count]{};
    for (uint32_t I = 0; I < Count; ++I) {
        Bindings[I].binding = I;
        Bindings[I].descriptorType = I == static_cast<uint32_t>(WeatherBinding::Uniform)
                                         ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER
                                     : IsStorageBinding(I) ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE
                                                           : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        Bindings[I].descriptorCount = 1u;
        Bindings[I].stageFlags =
            VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    }

    VkDescriptorSetLayoutCreateInfo SetInfo{};
    SetInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    SetInfo.bindingCount = Count;
    SetInfo.pBindings = Bindings;
    if (vkCreateDescriptorSetLayout(Device, &SetInfo, nullptr, &State.Pipes.SetLayout) != VK_SUCCESS) {
        return FailPipeline(State, "Atmosphere descriptor set layout");
    }

    VkPipelineLayoutCreateInfo LayoutInfo{};
    LayoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    LayoutInfo.setLayoutCount = 1u;
    LayoutInfo.pSetLayouts = &State.Pipes.SetLayout;
    if (vkCreatePipelineLayout(Device, &LayoutInfo, nullptr, &State.Pipes.Layout) != VK_SUCCESS) {
        return FailPipeline(State, "Atmosphere pipeline layout");
    }

    State.Pipes.Transmittance = CreateComputePipeline(State, Shaders::TransmittanceComp);
    State.Pipes.MultiScatter = CreateComputePipeline(State, Shaders::MultiScatterComp);
    State.Pipes.SkyView = CreateComputePipeline(State, Shaders::SkyViewComp);
    State.Pipes.Noise = CreateComputePipeline(State, Shaders::CloudNoiseComp);
    State.Pipes.DomePass =
        CreateComputePipeline(State, std::string(Shaders::CloudDensityGlsl) + Shaders::CloudDomeComp);
    State.Pipes.RaysPass =
        CreateComputePipeline(State, std::string(Shaders::CloudDensityGlsl) + Shaders::LightShaftsComp);
    State.Pipes.Composite = CreateComputePipeline(State, Shaders::CompositeComp);
    State.Pipes.AoPass = CreateComputePipeline(State, Shaders::AmbientOcclusionComp);
    State.Pipes.BloomPass = CreateComputePipeline(State, Shaders::BloomComp);
    State.Pipes.TaaPass = CreateComputePipeline(State, Shaders::TemporalAaComp);
    State.Pipes.HistPass = CreateComputePipeline(State, Shaders::HistogramComp);
    State.Pipes.CurvePass = CreateComputePipeline(State, Shaders::ToneCurveComp);

    if (!State.Pipes.Transmittance || !State.Pipes.MultiScatter || !State.Pipes.SkyView || !State.Pipes.Noise ||
        !State.Pipes.DomePass || !State.Pipes.RaysPass || !State.Pipes.Composite || !State.Pipes.AoPass ||
        !State.Pipes.BloomPass || !State.Pipes.TaaPass || !State.Pipes.HistPass || !State.Pipes.CurvePass) {
        return FailPipeline(State, "Atmosphere compute shaders");
    }

    State.Pipes.SamplerLinear = CreateSamplerResource(VK_FILTER_LINEAR, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
                                                      VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
    State.Pipes.SamplerRepeat =
        CreateSamplerResource(VK_FILTER_LINEAR, VK_SAMPLER_ADDRESS_MODE_REPEAT, VK_SAMPLER_ADDRESS_MODE_REPEAT);
    State.Pipes.SamplerNearest = CreateSamplerResource(VK_FILTER_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
                                                       VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
    State.Pipes.SamplerDome =
        CreateSamplerResource(VK_FILTER_LINEAR, VK_SAMPLER_ADDRESS_MODE_REPEAT, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);

    constexpr VkImageUsageFlags StorageSampled = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT;
    constexpr VkFormat Rgba16F = VK_FORMAT_R16G16B16A16_SFLOAT;
    if (!CreateImageResource(State.Images.TransmittanceLut, VK_IMAGE_TYPE_2D, Rgba16F, 256u, 64u, 1u, StorageSampled) ||
        !CreateImageResource(State.Images.MultiScatterLut, VK_IMAGE_TYPE_2D, Rgba16F, 32u, 32u, 1u, StorageSampled) ||
        !CreateImageResource(State.Images.SkyViewLut, VK_IMAGE_TYPE_2D, Rgba16F, 192u, 216u, 1u, StorageSampled) ||
        !CreateImageResource(State.Images.ShapeNoise, VK_IMAGE_TYPE_3D, VK_FORMAT_R8G8B8A8_UNORM, 128u, 128u, 128u,
                             StorageSampled) ||
        !CreateImageResource(State.Images.DetailNoise, VK_IMAGE_TYPE_3D, VK_FORMAT_R8G8B8A8_UNORM, 32u, 32u, 32u,
                             StorageSampled) ||
        !CreateImageResource(State.Images.Dummy2D, VK_IMAGE_TYPE_2D, Rgba16F, 1u, 1u, 1u, StorageSampled) ||
        !CreateImageResource(State.Images.Dummy3D, VK_IMAGE_TYPE_3D, VK_FORMAT_R8G8B8A8_UNORM, 1u, 1u, 1u,
                             StorageSampled) ||
        !CreateImageResource(State.Images.DummyStorage2D, VK_IMAGE_TYPE_2D, Rgba16F, 1u, 1u, 1u, StorageSampled) ||
        !CreateImageResource(State.Images.DummyStorage3D, VK_IMAGE_TYPE_3D, VK_FORMAT_R8G8B8A8_UNORM, 1u, 1u, 1u,
                             StorageSampled) ||
        !CreateImageResource(State.Images.Hist, VK_IMAGE_TYPE_2D, VK_FORMAT_R32_UINT, 128u, 1u, 1u,
                             StorageSampled | VK_IMAGE_USAGE_TRANSFER_DST_BIT)) {
        return FailPipeline(State, "Atmosphere LUT/noise images");
    }

    const VkDescriptorPoolSize PoolSizes[] = {{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 32u * 17u},
                                              {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 32u * 3u},
                                              {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 32u}};
    for (uint32_t I = 0; I < WeatherPipelineSet::PoolCount; ++I) {
        VkDescriptorPoolCreateInfo PoolInfo{};
        PoolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
        PoolInfo.maxSets = 32u;
        PoolInfo.poolSizeCount = 3u;
        PoolInfo.pPoolSizes = PoolSizes;
        if (vkCreateDescriptorPool(Device, &PoolInfo, nullptr, &State.Pipes.Pools[I]) != VK_SUCCESS) {
            return FailPipeline(State, "Atmosphere descriptor pool");
        }
    }
    return true;
}

void DestroyWeatherPipelines(WeatherRuntimeState& State) {
    const VkDevice Device = GetVkDevice();
    if (!Device) return;

    for (auto& [Key, View] : State.ExternalViews) {
        if (View != VK_NULL_HANDLE) vkDestroyImageView(Device, View, nullptr);
    }
    State.ExternalViews.clear();

    for (auto& [Fmt, Pipe] : State.Pipes.RainPipelines) {
        if (Pipe != VK_NULL_HANDLE) vkDestroyPipeline(Device, Pipe, nullptr);
    }
    State.Pipes.RainPipelines.clear();
    for (auto& [Key, Pipe] : State.Pipes.SkyPipelines) {
        if (Pipe != VK_NULL_HANDLE) vkDestroyPipeline(Device, Pipe, nullptr);
    }
    State.Pipes.SkyPipelines.clear();

    for (VkPipeline* Pipe :
         {&State.Pipes.Transmittance, &State.Pipes.MultiScatter, &State.Pipes.SkyView, &State.Pipes.Noise,
          &State.Pipes.DomePass, &State.Pipes.RaysPass, &State.Pipes.Composite, &State.Pipes.AoPass,
          &State.Pipes.BloomPass, &State.Pipes.TaaPass, &State.Pipes.HistPass, &State.Pipes.CurvePass}) {
        if (*Pipe != VK_NULL_HANDLE) vkDestroyPipeline(Device, *Pipe, nullptr);
        *Pipe = VK_NULL_HANDLE;
    }

    for (VkShaderModule Mod : State.Pipes.OwnedModules) {
        if (Mod != VK_NULL_HANDLE) vkDestroyShaderModule(Device, Mod, nullptr);
    }
    State.Pipes.OwnedModules.clear();

    for (VkSampler* Sampler : {&State.Pipes.SamplerLinear, &State.Pipes.SamplerRepeat, &State.Pipes.SamplerNearest,
                               &State.Pipes.SamplerDome}) {
        if (*Sampler != VK_NULL_HANDLE) vkDestroySampler(Device, *Sampler, nullptr);
        *Sampler = VK_NULL_HANDLE;
    }
    for (VkDescriptorPool& Pool : State.Pipes.Pools) {
        if (Pool != VK_NULL_HANDLE) vkDestroyDescriptorPool(Device, Pool, nullptr);
        Pool = VK_NULL_HANDLE;
    }
    if (State.Pipes.Layout != VK_NULL_HANDLE) vkDestroyPipelineLayout(Device, State.Pipes.Layout, nullptr);
    if (State.Pipes.SetLayout != VK_NULL_HANDLE) vkDestroyDescriptorSetLayout(Device, State.Pipes.SetLayout, nullptr);
    State.Pipes.Layout = VK_NULL_HANDLE;
    State.Pipes.SetLayout = VK_NULL_HANDLE;
}

void WeatherRenderer::OnShutdown(void*) {
    WeatherRuntimeState& State = GetWeatherState();
    const VkDevice Device = GetVkDevice();
    if (Device) vkDeviceWaitIdle(Device);
    State.CoverLoading = {};
    State.CoverStarted = false;

    for (VkImageResource* Img : {&State.Images.TransmittanceLut,
                                 &State.Images.MultiScatterLut,
                                 &State.Images.SkyViewLut,
                                 &State.Images.ShapeNoise,
                                 &State.Images.DetailNoise,
                                 &State.Images.CloudDome,
                                 &State.Images.Dummy2D,
                                 &State.Images.Dummy3D,
                                 &State.Images.DummyStorage2D,
                                 &State.Images.DummyStorage3D,
                                 &State.Images.SceneCopy,
                                 &State.Images.Result,
                                 &State.Images.Rays,
                                 &State.Images.Cover,
                                 &State.Images.Ao,
                                 &State.Images.History,
                                 &State.Images.NextHistory,
                                 &State.Images.TaaOut,
                                 &State.Images.Hist,
                                 &State.Images.Curve}) {
        DestroyImageResource(*Img);
    }
    for (int I = 0; I < 5; ++I) DestroyImageResource(State.Images.Bloom[I]);
    for (int I = 0; I < 4; ++I) DestroyImageResource(State.Images.BloomUp[I]);

    DestroyUploadRing(State.UploadRing);
    DestroyWeatherPipelines(State);
    FinalizeShaderCompiler();
    ShutdownVulkanLoader();
    State = {};
}

} // namespace SplatPortEngine::Mods::Atmosphere
