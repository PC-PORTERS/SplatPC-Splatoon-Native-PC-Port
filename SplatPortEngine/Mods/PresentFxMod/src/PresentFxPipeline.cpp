#include "PresentFxPipeline.hpp"
#include "PresentFxState.hpp"
#include "Utils.hpp"

#include <algorithm>
#include <array>
#include <filesystem>
#include <vector>

namespace SplatPortEngine::Mods::PresentFx {

namespace Detail {

struct PushConstants {
    float SrcSize[4];
    float DstSize[4];
    float Params[4];
};
static_assert(sizeof(PushConstants) == 48);

enum PipelineId {
    kPipeFxaa,
    kPipeSmaaEdge,
    kPipeSmaaWeight,
    kPipeSmaaBlend,
    kPipeFsrEasu,
    kPipeFsrRcas,
    kPipeAnime4kUpsample,
    kPipeAnime4kThin,
    kPipeAnime4kRefine,
    kPipeCount
};

constexpr const char* kShaderFiles[kPipeCount] = {
    "fxaa.comp",     "smaa_edge.comp",        "smaa_weight.comp",  "smaa_blend.comp",     "fsr_easu.comp",
    "fsr_rcas.comp", "anime4k_upsample.comp", "anime4k_thin.comp", "anime4k_refine.comp",
};

constexpr uint32_t kPoolCount = 4u;
constexpr uint32_t kSetsPerPool = 16u;

struct PipelineState {
    bool Ready{false};
    bool Failed{false};
    VkInstance Instance{VK_NULL_HANDLE};
    VkPhysicalDevice PhysicalDevice{VK_NULL_HANDLE};
    VkDevice Device{VK_NULL_HANDLE};
    VkQueue Queue{VK_NULL_HANDLE};
    bool (*CompileGlsl)(uint32_t, const char*, uint32_t**, size_t*, char*, size_t){nullptr};
    void (*FreeSpirv)(uint32_t*){nullptr};
    uint64_t (*GetRecordingSerial)(void){nullptr};
    uint64_t (*GetCompletedSerial)(void){nullptr};

    VkDescriptorSetLayout SetLayout{VK_NULL_HANDLE};
    VkPipelineLayout PipelineLayout{VK_NULL_HANDLE};
    VkSampler LinearSampler{VK_NULL_HANDLE};
    std::array<VkPipeline, kPipeCount> Pipelines{};
    std::array<bool, kPipeCount> PipelineFailed{};
    std::array<VkDescriptorPool, kPoolCount> Pools{};
    uint32_t PoolIndex{0u};
    uint32_t SetsUsedInPool{0u};

    FxImage Staging{};
    FxImage AaA{};
    FxImage AaB{};
    FxImage UpA{};
    FxImage UpB{};
    FxImage Dummy{};
    bool DummyInitialized{false};

    struct RetiredFxImage {
        FxImage Img{};
        uint64_t Serial{0u};
    };
    std::vector<RetiredFxImage> Retired;
};

PipelineState Fx;

static void LogMsg(SplatModLogLevel Level, const char* Msg) {
    const ModState& State = GetModState();
    if (State.Host && State.Host->log) State.Host->log(Level, "present_fx", "%s", Msg);
}

static std::filesystem::path ResolveShadersDir() {
    if (const std::string EnvDir = Utils::GetEnv("SPLATPORT_PRESENT_FX_SHADERS_DIR"); !EnvDir.empty()) {
        return std::filesystem::path(EnvDir);
    }
    const ModState& State = GetModState();
    if (State.Host && State.Host->mods_dir) {
        if (const char* Dir = State.Host->mods_dir(); Dir && *Dir) {
            return std::filesystem::path(Dir) / "PresentFxShaders";
        }
    }
    return {};
}

static void TransitionToGeneral(VkCommandBuffer Cb, VkImage Image, VkImageLayout OldLayout,
                                VkPipelineStageFlags2 SrcStage, VkAccessFlags2 SrcAccess,
                                VkPipelineStageFlags2 DstStage, VkAccessFlags2 DstAccess) {
    VkImageMemoryBarrier2 Barrier{};
    Barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
    Barrier.srcStageMask = SrcStage;
    Barrier.srcAccessMask = SrcAccess;
    Barrier.dstStageMask = DstStage;
    Barrier.dstAccessMask = DstAccess;
    Barrier.oldLayout = OldLayout;
    Barrier.newLayout = VK_IMAGE_LAYOUT_GENERAL;
    Barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    Barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    Barrier.image = Image;
    Barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0u, 1u, 0u, 1u};
    VkDependencyInfo Dep{};
    Dep.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    Dep.imageMemoryBarrierCount = 1u;
    Dep.pImageMemoryBarriers = &Barrier;
    vkCmdPipelineBarrier2(Cb, &Dep);
}

static bool EnsureLayouts() {
    if (Fx.PipelineLayout != VK_NULL_HANDLE) return true;
    if (Fx.Failed || !Fx.Ready) return false;

    const VkDescriptorSetLayoutBinding Bindings[] = {
        {0u, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1u, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
        {1u, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1u, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
        {2u, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1u, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
    };
    VkDescriptorSetLayoutCreateInfo Dsl{};
    Dsl.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    Dsl.bindingCount = 3u;
    Dsl.pBindings = Bindings;
    if (vkCreateDescriptorSetLayout(Fx.Device, &Dsl, nullptr, &Fx.SetLayout) != VK_SUCCESS) {
        Fx.Failed = true;
        LogMsg(SPLATMOD_LOG_ERROR, "failed to create descriptor set layout");
        return false;
    }

    VkPushConstantRange Push{};
    Push.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
    Push.offset = 0u;
    Push.size = sizeof(PushConstants);
    VkPipelineLayoutCreateInfo Pl{};
    Pl.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    Pl.setLayoutCount = 1u;
    Pl.pSetLayouts = &Fx.SetLayout;
    Pl.pushConstantRangeCount = 1u;
    Pl.pPushConstantRanges = &Push;
    if (vkCreatePipelineLayout(Fx.Device, &Pl, nullptr, &Fx.PipelineLayout) != VK_SUCCESS) {
        Fx.Failed = true;
        LogMsg(SPLATMOD_LOG_ERROR, "failed to create pipeline layout");
        return false;
    }

    VkSamplerCreateInfo Samp{};
    Samp.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    Samp.magFilter = VK_FILTER_LINEAR;
    Samp.minFilter = VK_FILTER_LINEAR;
    Samp.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    Samp.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    Samp.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    Samp.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    Samp.maxLod = VK_LOD_CLAMP_NONE;
    if (vkCreateSampler(Fx.Device, &Samp, nullptr, &Fx.LinearSampler) != VK_SUCCESS) {
        Fx.Failed = true;
        return false;
    }

    const VkDescriptorPoolSize PoolSizes[] = {
        {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, kSetsPerPool * 2u},
        {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, kSetsPerPool},
    };
    VkDescriptorPoolCreateInfo Pci{};
    Pci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    Pci.maxSets = kSetsPerPool;
    Pci.poolSizeCount = 2u;
    Pci.pPoolSizes = PoolSizes;
    for (uint32_t I = 0u; I < kPoolCount; ++I) {
        if (vkCreateDescriptorPool(Fx.Device, &Pci, nullptr, &Fx.Pools[I]) != VK_SUCCESS) {
            Fx.Failed = true;
            return false;
        }
    }

    if (!EnsureFxImage(Fx.Device, Fx.PhysicalDevice, Fx.Dummy, 1u, 1u)) {
        Fx.Failed = true;
        return false;
    }
    Fx.DummyInitialized = false;
    return true;
}

static VkPipeline PipelineFor(PipelineId Id) {
    if (!EnsureLayouts()) return VK_NULL_HANDLE;
    if (Fx.Pipelines[Id] != VK_NULL_HANDLE) return Fx.Pipelines[Id];
    if (Fx.PipelineFailed[Id]) return VK_NULL_HANDLE;
    if (!Fx.CompileGlsl || !Fx.FreeSpirv) return VK_NULL_HANDLE;

    const std::filesystem::path ShaderPath = ResolveShadersDir() / kShaderFiles[Id];
    const auto Source = Utils::ReadTextFile(ShaderPath.string());
    if (!Source) {
        Fx.PipelineFailed[Id] = true;
        LogMsg(SPLATMOD_LOG_ERROR, "missing compute shader file");
        return VK_NULL_HANDLE;
    }

    uint32_t* Words = nullptr;
    size_t WordCount = 0u;
    char LogBuf[512]{};
    if (!Fx.CompileGlsl(VK_SHADER_STAGE_COMPUTE_BIT, Source->c_str(), &Words, &WordCount, LogBuf, sizeof(LogBuf)) ||
        !Words || WordCount == 0u) {
        Fx.PipelineFailed[Id] = true;
        LogMsg(SPLATMOD_LOG_ERROR, LogBuf[0] ? LogBuf : "failed to compile compute shader");
        if (Words) Fx.FreeSpirv(Words);
        return VK_NULL_HANDLE;
    }

    VkShaderModuleCreateInfo Sm{};
    Sm.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    Sm.codeSize = WordCount * sizeof(uint32_t);
    Sm.pCode = Words;
    VkShaderModule Mod = VK_NULL_HANDLE;
    const VkResult SmRes = vkCreateShaderModule(Fx.Device, &Sm, nullptr, &Mod);
    Fx.FreeSpirv(Words);
    if (SmRes != VK_SUCCESS || Mod == VK_NULL_HANDLE) {
        Fx.PipelineFailed[Id] = true;
        LogMsg(SPLATMOD_LOG_ERROR, "vkCreateShaderModule failed");
        return VK_NULL_HANDLE;
    }

    VkComputePipelineCreateInfo Ci{};
    Ci.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
    Ci.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    Ci.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
    Ci.stage.module = Mod;
    Ci.stage.pName = "main";
    Ci.layout = Fx.PipelineLayout;
    VkPipeline Pipe = VK_NULL_HANDLE;
    const VkResult PipeRes = vkCreateComputePipelines(Fx.Device, VK_NULL_HANDLE, 1u, &Ci, nullptr, &Pipe);
    vkDestroyShaderModule(Fx.Device, Mod, nullptr);
    if (PipeRes != VK_SUCCESS) {
        Fx.PipelineFailed[Id] = true;
        LogMsg(SPLATMOD_LOG_ERROR, "vkCreateComputePipelines failed");
        return VK_NULL_HANDLE;
    }
    Fx.Pipelines[Id] = Pipe;
    return Pipe;
}

static VkDescriptorSet AllocateSet() {
    if (Fx.SetsUsedInPool >= kSetsPerPool) return VK_NULL_HANDLE;
    VkDescriptorSetAllocateInfo Ai{};
    Ai.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    Ai.descriptorPool = Fx.Pools[Fx.PoolIndex];
    Ai.descriptorSetCount = 1u;
    Ai.pSetLayouts = &Fx.SetLayout;
    VkDescriptorSet Set = VK_NULL_HANDLE;
    if (vkAllocateDescriptorSets(Fx.Device, &Ai, &Set) != VK_SUCCESS) return VK_NULL_HANDLE;
    ++Fx.SetsUsedInPool;
    return Set;
}

struct ImageRef {
    VkImage Handle{VK_NULL_HANDLE};
    VkImageView View{VK_NULL_HANDLE};
    uint32_t Width{0u};
    uint32_t Height{0u};
};

static bool DispatchPass(VkCommandBuffer Cb, PipelineId PipeId, ImageRef In0, ImageRef In1, FxImage& Out, uint32_t SrcW,
                         uint32_t SrcH, uint32_t DstW, uint32_t DstH, float Sharpness) {
    const VkPipeline Pipe = PipelineFor(PipeId);
    if (Pipe == VK_NULL_HANDLE) return false;
    const VkDescriptorSet Set = AllocateSet();
    if (Set == VK_NULL_HANDLE) return false;

    if (!Fx.DummyInitialized) {
        TransitionToGeneral(Cb, Fx.Dummy.Handle, VK_IMAGE_LAYOUT_UNDEFINED, VK_PIPELINE_STAGE_2_NONE, 0u,
                            VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        Fx.DummyInitialized = true;
    }
    const VkImageView View1 = In1.View != VK_NULL_HANDLE ? In1.View : Fx.Dummy.View;

    const VkDescriptorImageInfo Infos[3] = {
        {Fx.LinearSampler, In0.View, VK_IMAGE_LAYOUT_GENERAL},
        {Fx.LinearSampler, View1, VK_IMAGE_LAYOUT_GENERAL},
        {VK_NULL_HANDLE, Out.View, VK_IMAGE_LAYOUT_GENERAL},
    };
    VkWriteDescriptorSet Writes[3]{};
    for (uint32_t I = 0u; I < 3u; ++I) {
        Writes[I].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        Writes[I].dstSet = Set;
        Writes[I].dstBinding = I;
        Writes[I].descriptorCount = 1u;
        Writes[I].descriptorType =
            (I < 2u) ? VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER : VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
        Writes[I].pImageInfo = &Infos[I];
    }
    vkUpdateDescriptorSets(Fx.Device, 3u, Writes, 0u, nullptr);

    const bool OutFirstUse = !Out.Initialized;
    TransitionToGeneral(Cb, Out.Handle, OutFirstUse ? VK_IMAGE_LAYOUT_UNDEFINED : VK_IMAGE_LAYOUT_GENERAL,
                        OutFirstUse ? VK_PIPELINE_STAGE_2_NONE : VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                        OutFirstUse ? 0u : (VK_ACCESS_2_SHADER_SAMPLED_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT),
                        VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
    Out.Initialized = true;

    const PushConstants Pc{
        {float(SrcW), float(SrcH), 1.0f / float(std::max(1u, SrcW)), 1.0f / float(std::max(1u, SrcH))},
        {float(DstW), float(DstH), 1.0f / float(std::max(1u, DstW)), 1.0f / float(std::max(1u, DstH))},
        {Sharpness, 0.0f, 0.0f, 0.0f},
    };
    vkCmdBindPipeline(Cb, VK_PIPELINE_BIND_POINT_COMPUTE, Pipe);
    vkCmdBindDescriptorSets(Cb, VK_PIPELINE_BIND_POINT_COMPUTE, Fx.PipelineLayout, 0u, 1u, &Set, 0u, nullptr);
    vkCmdPushConstants(Cb, Fx.PipelineLayout, VK_SHADER_STAGE_COMPUTE_BIT, 0u, sizeof(Pc), &Pc);
    vkCmdDispatch(Cb, (DstW + 7u) / 8u, (DstH + 7u) / 8u, 1u);

    TransitionToGeneral(Cb, Out.Handle, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                        VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
                        VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT |
                            VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                        VK_ACCESS_2_SHADER_SAMPLED_READ_BIT | VK_ACCESS_2_TRANSFER_READ_BIT);
    return true;
}

static void ReapRetiredImages() {
    if (Fx.Device == VK_NULL_HANDLE || !Fx.GetCompletedSerial || Fx.Retired.empty()) return;
    const uint64_t Done = Fx.GetCompletedSerial();
    size_t OutIdx = 0u;
    for (size_t I = 0u; I < Fx.Retired.size(); ++I) {
        if (Fx.Retired[I].Serial <= Done) {
            DestroyFxImage(Fx.Device, Fx.Retired[I].Img);
        } else {
            if (OutIdx != I) Fx.Retired[OutIdx] = Fx.Retired[I];
            ++OutIdx;
        }
    }
    Fx.Retired.resize(OutIdx);
}

static bool EnsurePooledImage(FxImage& Img, uint32_t W, uint32_t H) {
    if (Img.Handle != VK_NULL_HANDLE && (Img.Width != W || Img.Height != H) && Fx.GetRecordingSerial &&
        Fx.GetCompletedSerial) {
        Fx.Retired.push_back({Img, Fx.GetRecordingSerial()});
        Img = {};
    }
    return EnsureFxImage(Fx.Device, Fx.PhysicalDevice, Img, W, H);
}

struct PassContext {
    VkCommandBuffer Cb{VK_NULL_HANDLE};
    uint32_t DstW{0u};
    uint32_t DstH{0u};
    float Sharpness{0.0f};
};

static ImageRef RefOf(const FxImage& Img) {
    return {Img.Handle, Img.View, Img.Width, Img.Height};
}

static bool RunPass(const PassContext& C, PipelineId Id, ImageRef In0, ImageRef In1, FxImage& Out) {
    return DispatchPass(C.Cb, Id, In0, In1, Out, In0.Width, In0.Height, Out.Width, Out.Height, C.Sharpness);
}

static bool StageSource(const PassContext& C, ImageRef& Cur) {
    if (!EnsurePooledImage(Fx.Staging, Cur.Width, Cur.Height)) return false;
    const bool First = !Fx.Staging.Initialized;
    TransitionToGeneral(C.Cb, Fx.Staging.Handle, First ? VK_IMAGE_LAYOUT_UNDEFINED : VK_IMAGE_LAYOUT_GENERAL,
                        First ? VK_PIPELINE_STAGE_2_NONE : VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                        First ? 0u : VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                        VK_ACCESS_2_TRANSFER_WRITE_BIT);
    Fx.Staging.Initialized = true;
    VkImageBlit Blit{};
    Blit.srcSubresource = Blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0u, 0u, 1u};
    Blit.srcOffsets[1] = {int32_t(Cur.Width), int32_t(Cur.Height), 1};
    Blit.dstOffsets[1] = {int32_t(Cur.Width), int32_t(Cur.Height), 1};
    vkCmdBlitImage(C.Cb, Cur.Handle, VK_IMAGE_LAYOUT_GENERAL, Fx.Staging.Handle, VK_IMAGE_LAYOUT_GENERAL, 1u, &Blit,
                   VK_FILTER_NEAREST);
    TransitionToGeneral(C.Cb, Fx.Staging.Handle, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                        VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                        VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    Cur = RefOf(Fx.Staging);
    return true;
}

static bool ApplyFxaa(const PassContext& C, ImageRef& Cur) {
    if (!EnsurePooledImage(Fx.AaA, Cur.Width, Cur.Height)) return false;
    if (!RunPass(C, kPipeFxaa, Cur, {}, Fx.AaA)) return false;
    Cur = RefOf(Fx.AaA);
    return true;
}

static bool ApplySmaa(const PassContext& C, ImageRef& Cur) {
    if (!EnsurePooledImage(Fx.AaA, Cur.Width, Cur.Height) || !EnsurePooledImage(Fx.AaB, Cur.Width, Cur.Height)) {
        return false;
    }
    if (!RunPass(C, kPipeSmaaEdge, Cur, {}, Fx.AaA)) return false;
    if (!RunPass(C, kPipeSmaaWeight, RefOf(Fx.AaA), {}, Fx.AaB)) return false;
    if (!RunPass(C, kPipeSmaaBlend, Cur, RefOf(Fx.AaB), Fx.AaA)) return false;
    Cur = RefOf(Fx.AaA);
    return true;
}

static bool EnsureUpscaleImages(const PassContext& C) {
    return EnsurePooledImage(Fx.UpA, C.DstW, C.DstH) && EnsurePooledImage(Fx.UpB, C.DstW, C.DstH);
}

static bool ApplyFsr(const PassContext& C, ImageRef& Cur) {
    if (Cur.Width == C.DstW && Cur.Height == C.DstH) {
        if (!EnsurePooledImage(Fx.UpA, C.DstW, C.DstH)) return false;
        if (!RunPass(C, kPipeFsrRcas, Cur, {}, Fx.UpA)) return false;
        Cur = RefOf(Fx.UpA);
        return true;
    }
    if (!EnsureUpscaleImages(C)) return false;
    if (!RunPass(C, kPipeFsrEasu, Cur, {}, Fx.UpA)) return false;
    if (!RunPass(C, kPipeFsrRcas, RefOf(Fx.UpA), {}, Fx.UpB)) return false;
    Cur = RefOf(Fx.UpB);
    return true;
}

static bool ApplyAnime4k(const PassContext& C, ImageRef& Cur) {
    if (!EnsureUpscaleImages(C)) return false;
    if (Cur.Width != C.DstW || Cur.Height != C.DstH) {
        if (!RunPass(C, kPipeAnime4kUpsample, Cur, {}, Fx.UpA)) return false;
        if (!RunPass(C, kPipeAnime4kThin, RefOf(Fx.UpA), {}, Fx.UpB)) return false;
        if (!RunPass(C, kPipeAnime4kRefine, RefOf(Fx.UpB), {}, Fx.UpA)) return false;
        Cur = RefOf(Fx.UpA);
        return true;
    }
    if (!RunPass(C, kPipeAnime4kThin, Cur, {}, Fx.UpA)) return false;
    if (!RunPass(C, kPipeAnime4kRefine, RefOf(Fx.UpA), {}, Fx.UpB)) return false;
    Cur = RefOf(Fx.UpB);
    return true;
}

static bool ApplyAntiAliasing(const PassContext& C, int Mode, ImageRef& Cur) {
    if (Mode == static_cast<int>(AntiAliasingMode::Fxaa)) return ApplyFxaa(C, Cur);
    if (Mode == static_cast<int>(AntiAliasingMode::Smaa)) return ApplySmaa(C, Cur);
    return true;
}

static bool ApplyUpscaler(const PassContext& C, int Mode, ImageRef& Cur) {
    if (Mode == static_cast<int>(UpscalerMode::Fsr)) return ApplyFsr(C, Cur);
    if (Mode == static_cast<int>(UpscalerMode::Anime4K)) return ApplyAnime4k(C, Cur);
    return true;
}

static bool ValidPresentInfo(const SplatModPresentInfo* Info, const SplatModPresentOutput* Out) {
    return Fx.Ready && !Fx.Failed && Info && Out && Info->command_buffer && Info->src_image && Info->src_view &&
           Info->src_width != 0u && Info->src_height != 0u && Info->dst_width != 0u && Info->dst_height != 0u;
}

static void ResetDescriptorPool() {
    Fx.PoolIndex = (Fx.PoolIndex + 1u) % kPoolCount;
    vkResetDescriptorPool(Fx.Device, Fx.Pools[Fx.PoolIndex], 0u);
    Fx.SetsUsedInPool = 0u;
}

} // namespace Detail

void OnVulkanInit(const SplatModVulkanContext* Ctx, void*) {
    OnVulkanShutdown(nullptr);
    if (!Ctx || Ctx->struct_size < sizeof(SplatModVulkanContext) || !Ctx->vk_get_instance_proc_addr ||
        !Ctx->compile_glsl || !Ctx->free_spirv || !Ctx->instance || !Ctx->physical_device || !Ctx->device ||
        !Ctx->queue) {
        Detail::LogMsg(SPLATMOD_LOG_WARN, "ModSdk Vulkan context missing required fields for PresentFxMod");
        return;
    }
    volkInitializeCustom(reinterpret_cast<PFN_vkGetInstanceProcAddr>(Ctx->vk_get_instance_proc_addr));
    Detail::Fx.Instance = reinterpret_cast<VkInstance>(Ctx->instance);
    Detail::Fx.PhysicalDevice = reinterpret_cast<VkPhysicalDevice>(Ctx->physical_device);
    Detail::Fx.Device = reinterpret_cast<VkDevice>(Ctx->device);
    Detail::Fx.Queue = reinterpret_cast<VkQueue>(Ctx->queue);
    Detail::Fx.CompileGlsl = Ctx->compile_glsl;
    Detail::Fx.FreeSpirv = Ctx->free_spirv;
    Detail::Fx.GetRecordingSerial = Ctx->get_recording_serial;
    Detail::Fx.GetCompletedSerial = Ctx->get_completed_serial;
    volkLoadInstance(Detail::Fx.Instance);
    uint32_t FamilyCount = 0u;
    vkGetPhysicalDeviceQueueFamilyProperties(Detail::Fx.PhysicalDevice, &FamilyCount, nullptr);
    std::vector<VkQueueFamilyProperties> Families(FamilyCount);
    if (FamilyCount > 0u) {
        vkGetPhysicalDeviceQueueFamilyProperties(Detail::Fx.PhysicalDevice, &FamilyCount, Families.data());
    }
    if (Ctx->queue_family >= FamilyCount || (Families[Ctx->queue_family].queueFlags & VK_QUEUE_COMPUTE_BIT) == 0u) {
        Detail::LogMsg(SPLATMOD_LOG_WARN, "Vulkan queue family lacks compute support; disabling PresentFxMod");
        OnVulkanShutdown(nullptr);
        return;
    }
    volkLoadDevice(Detail::Fx.Device);
    Detail::Fx.Ready = true;
    Detail::Fx.Failed = false;
}

bool OnVulkanPresent(const SplatModPresentInfo* Info, SplatModPresentOutput* Out, void*) {
    if (!Detail::ValidPresentInfo(Info, Out)) return false;

    const ModState& State = GetModState();
    const int AaMode = State.AaMode.load(std::memory_order_relaxed);
    const int Upscaler = State.Upscaler.load(std::memory_order_relaxed);
    if (AaMode == static_cast<int>(AntiAliasingMode::Off) && Upscaler == static_cast<int>(UpscalerMode::Off)) {
        return false;
    }
    if (!Detail::EnsureLayouts()) return false;
    Detail::ReapRetiredImages();
    Detail::ResetDescriptorPool();

    const Detail::PassContext Ctx{
        reinterpret_cast<VkCommandBuffer>(Info->command_buffer), Info->dst_width, Info->dst_height,
        std::clamp(float(State.Sharpness.load(std::memory_order_relaxed)) / 100.0f, 0.0f, 1.0f)};
    Detail::ImageRef Cur{reinterpret_cast<VkImage>(Info->src_image), reinterpret_cast<VkImageView>(Info->src_view),
                         Info->src_width, Info->src_height};
    const bool NeedsStaging = (Info->src_tex_width && Info->src_tex_width != Info->src_width) ||
                              (Info->src_tex_height && Info->src_tex_height != Info->src_height);
    if (NeedsStaging && !Detail::StageSource(Ctx, Cur)) return false;
    if (!Detail::ApplyAntiAliasing(Ctx, AaMode, Cur) || !Detail::ApplyUpscaler(Ctx, Upscaler, Cur)) return false;

    Out->image = Cur.Handle;
    Out->view = Cur.View;
    Out->format = static_cast<uint32_t>(VK_FORMAT_R8G8B8A8_UNORM);
    Out->width = Cur.Width;
    Out->height = Cur.Height;
    Out->tex_width = Cur.Width;
    Out->tex_height = Cur.Height;
    return true;
}

void OnVulkanShutdown(void*) {
    if (Detail::Fx.Device != VK_NULL_HANDLE) {
        for (VkPipeline& P : Detail::Fx.Pipelines) {
            if (P != VK_NULL_HANDLE) vkDestroyPipeline(Detail::Fx.Device, P, nullptr);
            P = VK_NULL_HANDLE;
        }
        for (VkDescriptorPool& Pool : Detail::Fx.Pools) {
            if (Pool != VK_NULL_HANDLE) vkDestroyDescriptorPool(Detail::Fx.Device, Pool, nullptr);
            Pool = VK_NULL_HANDLE;
        }
        if (Detail::Fx.LinearSampler != VK_NULL_HANDLE) {
            vkDestroySampler(Detail::Fx.Device, Detail::Fx.LinearSampler, nullptr);
        }
        if (Detail::Fx.PipelineLayout != VK_NULL_HANDLE) {
            vkDestroyPipelineLayout(Detail::Fx.Device, Detail::Fx.PipelineLayout, nullptr);
        }
        if (Detail::Fx.SetLayout != VK_NULL_HANDLE) {
            vkDestroyDescriptorSetLayout(Detail::Fx.Device, Detail::Fx.SetLayout, nullptr);
        }
        DestroyFxImage(Detail::Fx.Device, Detail::Fx.Staging);
        DestroyFxImage(Detail::Fx.Device, Detail::Fx.AaA);
        DestroyFxImage(Detail::Fx.Device, Detail::Fx.AaB);
        DestroyFxImage(Detail::Fx.Device, Detail::Fx.UpA);
        DestroyFxImage(Detail::Fx.Device, Detail::Fx.UpB);
        DestroyFxImage(Detail::Fx.Device, Detail::Fx.Dummy);
        for (auto& R : Detail::Fx.Retired) DestroyFxImage(Detail::Fx.Device, R.Img);
    }
    Detail::Fx = {};
}

} // namespace SplatPortEngine::Mods::PresentFx
