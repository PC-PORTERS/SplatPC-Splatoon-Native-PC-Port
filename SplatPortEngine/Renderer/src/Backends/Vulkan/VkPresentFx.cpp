// VkPresentFx.cpp - Vulkan compute post-processing for FXAA, SMAA, FSR 1.0, and Anime4K.
#include "Backends/Vulkan/PresentFx.hpp"
#include "Backends/Vulkan/PresentFxShaders.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkHazardTracker.hpp"
#include "Backends/Vulkan/VkShader.hpp"
#include "Backends/Vulkan/VkSync.hpp"
#include "Ui/DisplaySettings.hpp"
#include "Utils.hpp"

#include <algorithm>
#include <array>

namespace SplatPortEngine::Renderer::Vulkan::PresentFx {
namespace PresentFxDetail {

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

constexpr const char* kShaderSources[kPipeCount] = {
    PresentFxShaders::kFxaaShader,
    PresentFxShaders::kSmaaEdgeShader,
    PresentFxShaders::kSmaaWeightShader,
    PresentFxShaders::kSmaaBlendShader,
    PresentFxShaders::kFsrEasuShader,
    PresentFxShaders::kFsrRcasShader,
    PresentFxShaders::kAnime4kUpsampleShader,
    PresentFxShaders::kAnime4kThinShader,
    PresentFxShaders::kAnime4kRefineShader,
};

struct State {
    bool LayoutFailed{false};
    VkDescriptorSetLayout SetLayout{VK_NULL_HANDLE};
    VkPipelineLayout PipelineLayout{VK_NULL_HANDLE};
    std::array<VkPipeline, kPipeCount> Pipelines{};
    VkDescriptorPool Pool{VK_NULL_HANDLE};
    uint32_t PoolSets{0u};

    Image Staging{};
    Image AaA{};
    Image AaB{};
    Image UpA{};
    Image UpB{};
    Image Dummy{};
};

State FxState;

constexpr VkImageUsageFlags kFxUsage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
                                       VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;

bool EnsureImage(Image& Img, uint32_t W, uint32_t H) {
    if (Img.Handle != VK_NULL_HANDLE && Img.Desc.Width == W && Img.Desc.Height == H &&
        Img.Desc.Format == VK_FORMAT_R8G8B8A8_UNORM &&
        (Img.Desc.Usage & (VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT)) ==
            (VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT)) {
        return true;
    }
    DestroyImage(Img);
    ImageDesc Desc{};
    Desc.Type = VK_IMAGE_TYPE_2D;
    Desc.Format = VK_FORMAT_R8G8B8A8_UNORM;
    Desc.Width = W;
    Desc.Height = H;
    Desc.Usage = kFxUsage;
    return CreateImage(Img, Desc);
}

bool EnsureLayouts() {
    if (FxState.PipelineLayout != VK_NULL_HANDLE) return true;
    if (FxState.LayoutFailed) return false;
    const VkDevice Dev = GetDevice();
    const VkDescriptorSetLayoutBinding Bindings[] = {
        {0u, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1u, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
        {1u, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1u, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
        {2u, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1u, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
    };
    VkDescriptorSetLayoutCreateInfo Dsl{};
    Dsl.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    Dsl.bindingCount = 3u;
    Dsl.pBindings = Bindings;
    if (vkCreateDescriptorSetLayout(Dev, &Dsl, nullptr, &FxState.SetLayout) != VK_SUCCESS) {
        FxState.LayoutFailed = true;
        Utils::TraceLog(Utils::LogLevel::Error, "present_fx", "failed to create descriptor set layout");
        return false;
    }
    VkPushConstantRange Push{};
    Push.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
    Push.offset = 0u;
    Push.size = sizeof(PushConstants);
    VkPipelineLayoutCreateInfo Pl{};
    Pl.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    Pl.setLayoutCount = 1u;
    Pl.pSetLayouts = &FxState.SetLayout;
    Pl.pushConstantRangeCount = 1u;
    Pl.pPushConstantRanges = &Push;
    if (vkCreatePipelineLayout(Dev, &Pl, nullptr, &FxState.PipelineLayout) != VK_SUCCESS) {
        FxState.LayoutFailed = true;
        Utils::TraceLog(Utils::LogLevel::Error, "present_fx", "failed to create pipeline layout");
        return false;
    }
    if (!EnsureImage(FxState.Dummy, 1u, 1u)) {
        FxState.LayoutFailed = true;
        return false;
    }
    return true;
}

VkPipeline PipelineFor(PipelineId Id) {
    if (!EnsureLayouts()) return VK_NULL_HANDLE;
    if (FxState.Pipelines[Id] != VK_NULL_HANDLE) return FxState.Pipelines[Id];
    const VkShaderModule Mod = GetOrCreateShaderModule(VK_SHADER_STAGE_COMPUTE_BIT, kShaderSources[Id]);
    if (Mod == VK_NULL_HANDLE) {
        Utils::TraceLog(Utils::LogLevel::Error, "present_fx", "failed to compile compute shader %d", int(Id));
        return VK_NULL_HANDLE;
    }
    VkComputePipelineCreateInfo Ci{};
    Ci.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
    Ci.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    Ci.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
    Ci.stage.module = Mod;
    Ci.stage.pName = "main";
    Ci.layout = FxState.PipelineLayout;
    VkPipeline Pipe = VK_NULL_HANDLE;
    if (vkCreateComputePipelines(GetDevice(), GetPipelineCache(), 1u, &Ci, nullptr, &Pipe) != VK_SUCCESS) {
        Utils::TraceLog(Utils::LogLevel::Error, "present_fx", "failed to create compute pipeline %d", int(Id));
        return VK_NULL_HANDLE;
    }
    FxState.Pipelines[Id] = Pipe;
    return Pipe;
}

VkDescriptorSet AllocateSet() {
    const VkDevice Dev = GetDevice();
    if (FxState.PoolSets == 64u) {
        const VkDescriptorPool Retired = FxState.Pool;
        DeferCleanup([Dev, Retired]() { vkDestroyDescriptorPool(Dev, Retired, nullptr); });
        FxState.Pool = VK_NULL_HANDLE;
        FxState.PoolSets = 0u;
    }
    if (FxState.Pool == VK_NULL_HANDLE) {
        const VkDescriptorPoolSize Sizes[] = {
            {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 64u * 2u},
            {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 64u},
        };
        VkDescriptorPoolCreateInfo Ci{};
        Ci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
        Ci.maxSets = 64u;
        Ci.poolSizeCount = 2u;
        Ci.pPoolSizes = Sizes;
        if (vkCreateDescriptorPool(Dev, &Ci, nullptr, &FxState.Pool) != VK_SUCCESS) return VK_NULL_HANDLE;
    }
    VkDescriptorSetAllocateInfo Ai{};
    Ai.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    Ai.descriptorPool = FxState.Pool;
    Ai.descriptorSetCount = 1u;
    Ai.pSetLayouts = &FxState.SetLayout;
    VkDescriptorSet Set = VK_NULL_HANDLE;
    if (vkAllocateDescriptorSets(Dev, &Ai, &Set) != VK_SUCCESS) return VK_NULL_HANDLE;
    ++FxState.PoolSets;
    return Set;
}

VkSampler ClampSampler(VkFilter Filter) {
    VkSamplerCreateInfo S{};
    S.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    S.magFilter = S.minFilter = Filter;
    S.addressModeU = S.addressModeV = S.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    return GetSampler(S);
}

VkImageView View2D(Image& Img) {
    ImageViewDesc V{};
    V.Type = VK_IMAGE_VIEW_TYPE_2D;
    V.Format = Img.Desc.Format;
    V.Aspect = VK_IMAGE_ASPECT_COLOR_BIT;
    return GetImageView(Img, V);
}

bool DispatchPass(PipelineId PipeId, Image& In0, Image* In1, Image& Out, uint32_t SrcW, uint32_t SrcH, uint32_t DstW,
                  uint32_t DstH, float Sharpness, bool Linear0 = true) {
    const VkPipeline Pipe = PipelineFor(PipeId);
    if (Pipe == VK_NULL_HANDLE) return false;
    const VkDescriptorSet Set = AllocateSet();
    if (Set == VK_NULL_HANDLE) return false;
    Image& Tex1Img = In1 ? *In1 : FxState.Dummy;
    const VkDescriptorImageInfo Infos[3] = {
        {ClampSampler(Linear0 ? VK_FILTER_LINEAR : VK_FILTER_NEAREST), View2D(In0), VK_IMAGE_LAYOUT_GENERAL},
        {ClampSampler(VK_FILTER_LINEAR), View2D(Tex1Img), VK_IMAGE_LAYOUT_GENERAL},
        {VK_NULL_HANDLE, View2D(Out), VK_IMAGE_LAYOUT_GENERAL},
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
    vkUpdateDescriptorSets(GetDevice(), 3u, Writes, 0u, nullptr);

    const PushConstants Pc{
        {float(SrcW), float(SrcH), 1.0f / float(std::max(1u, SrcW)), 1.0f / float(std::max(1u, SrcH))},
        {float(DstW), float(DstH), 1.0f / float(std::max(1u, DstW)), 1.0f / float(std::max(1u, DstH))},
        {Sharpness, 0.0f, 0.0f, 0.0f},
    };

    Image* ReadImgs[2] = {&In0, &Tex1Img};
    SyncImagesForRead(ReadImgs, 2u, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    SyncImageForWrite(Out, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT, true);

    const VkCommandBuffer Cb = GetCommandBuffer();
    vkCmdBindPipeline(Cb, VK_PIPELINE_BIND_POINT_COMPUTE, Pipe);
    vkCmdBindDescriptorSets(Cb, VK_PIPELINE_BIND_POINT_COMPUTE, FxState.PipelineLayout, 0u, 1u, &Set, 0u, nullptr);
    vkCmdPushConstants(Cb, FxState.PipelineLayout, VK_SHADER_STAGE_COMPUTE_BIT, 0u, sizeof(Pc), &Pc);
    vkCmdDispatch(Cb, (DstW + 7u) / 8u, (DstH + 7u) / 8u, 1u);
    NoteImageWriteStage(Out, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
    return true;
}

Image* SampledSource(const Image& Source, uint32_t W, uint32_t H) {
    auto& Mut = const_cast<Image&>(Source);
    if ((Source.Desc.Usage & VK_IMAGE_USAGE_SAMPLED_BIT) && Source.Desc.Format == VK_FORMAT_R8G8B8A8_UNORM &&
        Source.Desc.Width == W && Source.Desc.Height == H) {
        return &Mut;
    }
    if (!EnsureImage(FxState.Staging, W, H)) return nullptr;
    SyncImageForRead(Mut, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
    SyncImageForWrite(FxState.Staging, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, true);
    const VkCommandBuffer Cb = GetCommandBuffer();
    if (Source.Desc.Format == VK_FORMAT_R8G8B8A8_UNORM) {
        VkImageCopy Cp{};
        Cp.srcSubresource = Cp.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0u, 0u, 1u};
        Cp.extent = {W, H, 1u};
        vkCmdCopyImage(Cb, Mut.Handle, VK_IMAGE_LAYOUT_GENERAL, FxState.Staging.Handle, VK_IMAGE_LAYOUT_GENERAL, 1u,
                       &Cp);
    } else {
        VkImageBlit Blit{};
        Blit.srcSubresource = Blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0u, 0u, 1u};
        Blit.srcOffsets[1] = {int32_t(W), int32_t(H), 1};
        Blit.dstOffsets[1] = {int32_t(W), int32_t(H), 1};
        vkCmdBlitImage(Cb, Mut.Handle, VK_IMAGE_LAYOUT_GENERAL, FxState.Staging.Handle, VK_IMAGE_LAYOUT_GENERAL, 1u,
                       &Blit, VK_FILTER_NEAREST);
    }
    NoteImageWriteStage(FxState.Staging, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
    return &FxState.Staging;
}

} // namespace PresentFxDetail
using namespace PresentFxDetail;

Output ApplyExplicit(const Image& Source, uint32_t SrcW, uint32_t SrcH, uint32_t DstW, uint32_t DstH, int AaMode,
                     int Upscaler, int SharpnessPct) {
    if (!IsDeviceReady() || Source.Handle == VK_NULL_HANDLE || !SrcW || !SrcH || !DstW || !DstH) return {};
    const int OffAa = static_cast<int>(Ui::AntiAliasingMode::Off);
    const int FxaaAa = static_cast<int>(Ui::AntiAliasingMode::Fxaa);
    const int SmaaAa = static_cast<int>(Ui::AntiAliasingMode::Smaa);
    const int OffUp = static_cast<int>(Ui::UpscalerMode::Off);
    const int FsrUp = static_cast<int>(Ui::UpscalerMode::Fsr);
    const int AnimeUp = static_cast<int>(Ui::UpscalerMode::Anime4K);

    if (AaMode == OffAa && Upscaler == OffUp) return {};

    Image* Cur = SampledSource(Source, SrcW, SrcH);
    if (!Cur) return {};
    uint32_t CurW = SrcW, CurH = SrcH;
    const float Sharpness = std::clamp(float(SharpnessPct) / 100.0f, 0.0f, 1.0f);

    if (AaMode == FxaaAa) {
        if (!EnsureImage(FxState.AaA, SrcW, SrcH) ||
            !DispatchPass(kPipeFxaa, *Cur, nullptr, FxState.AaA, SrcW, SrcH, SrcW, SrcH, Sharpness)) {
            return {};
        }
        Cur = &FxState.AaA;
    } else if (AaMode == SmaaAa) {
        if (!EnsureImage(FxState.AaA, SrcW, SrcH) || !EnsureImage(FxState.AaB, SrcW, SrcH)) return {};
        if (!DispatchPass(kPipeSmaaEdge, *Cur, nullptr, FxState.AaA, SrcW, SrcH, SrcW, SrcH, Sharpness)) return {};
        if (!DispatchPass(kPipeSmaaWeight, FxState.AaA, nullptr, FxState.AaB, SrcW, SrcH, SrcW, SrcH, Sharpness)) {
            return {};
        }
        if (!DispatchPass(kPipeSmaaBlend, *Cur, &FxState.AaB, FxState.AaA, SrcW, SrcH, SrcW, SrcH, Sharpness)) {
            return {};
        }
        Cur = &FxState.AaA;
    }

    if (Upscaler == FsrUp) {
        if (!EnsureImage(FxState.UpA, DstW, DstH) || !EnsureImage(FxState.UpB, DstW, DstH)) return {};
        if (SrcW == DstW && SrcH == DstH) {
            if (!DispatchPass(kPipeFsrRcas, *Cur, nullptr, FxState.UpA, CurW, CurH, DstW, DstH, Sharpness)) return {};
            Cur = &FxState.UpA;
        } else {
            if (!DispatchPass(kPipeFsrEasu, *Cur, nullptr, FxState.UpA, CurW, CurH, DstW, DstH, Sharpness)) return {};
            if (!DispatchPass(kPipeFsrRcas, FxState.UpA, nullptr, FxState.UpB, DstW, DstH, DstW, DstH, Sharpness)) {
                return {};
            }
            Cur = &FxState.UpB;
        }
        CurW = DstW;
        CurH = DstH;
    } else if (Upscaler == AnimeUp) {
        if (!EnsureImage(FxState.UpA, DstW, DstH) || !EnsureImage(FxState.UpB, DstW, DstH)) return {};
        if (SrcW != DstW || SrcH != DstH) {
            if (!DispatchPass(kPipeAnime4kUpsample, *Cur, nullptr, FxState.UpA, CurW, CurH, DstW, DstH, Sharpness)) {
                return {};
            }
            if (!DispatchPass(kPipeAnime4kThin, FxState.UpA, nullptr, FxState.UpB, DstW, DstH, DstW, DstH, Sharpness)) {
                return {};
            }
            if (!DispatchPass(kPipeAnime4kRefine, FxState.UpB, nullptr, FxState.UpA, DstW, DstH, DstW, DstH,
                              Sharpness)) {
                return {};
            }
            Cur = &FxState.UpA;
        } else {
            if (!DispatchPass(kPipeAnime4kThin, *Cur, nullptr, FxState.UpA, CurW, CurH, DstW, DstH, Sharpness)) {
                return {};
            }
            if (!DispatchPass(kPipeAnime4kRefine, FxState.UpA, nullptr, FxState.UpB, DstW, DstH, DstW, DstH,
                              Sharpness)) {
                return {};
            }
            Cur = &FxState.UpB;
        }
        CurW = DstW;
        CurH = DstH;
    }

    return {Cur, CurW, CurH};
}

Output Apply(const Image& Source, uint32_t SrcW, uint32_t SrcH, uint32_t DstW, uint32_t DstH) {
    const auto& Cfg = Ui::GetDisplayConfig();
    const int Aa = Cfg.AaMode.load(std::memory_order_relaxed);
    const int Upscaler = Cfg.Upscaler.load(std::memory_order_relaxed);
    const int Sharpness = Cfg.UpscalerSharpness.load(std::memory_order_relaxed);
    return ApplyExplicit(Source, SrcW, SrcH, DstW, DstH, Aa, Upscaler, Sharpness);
}

void Shutdown() {
    if (!IsDeviceReady()) {
        FxState = {};
        return;
    }
    const VkDevice Dev = GetDevice();
    for (VkPipeline& P : FxState.Pipelines) {
        if (P != VK_NULL_HANDLE) vkDestroyPipeline(Dev, P, nullptr);
        P = VK_NULL_HANDLE;
    }
    if (FxState.PipelineLayout != VK_NULL_HANDLE) vkDestroyPipelineLayout(Dev, FxState.PipelineLayout, nullptr);
    if (FxState.SetLayout != VK_NULL_HANDLE) vkDestroyDescriptorSetLayout(Dev, FxState.SetLayout, nullptr);
    if (FxState.Pool != VK_NULL_HANDLE) vkDestroyDescriptorPool(Dev, FxState.Pool, nullptr);
    DestroyImage(FxState.Staging);
    DestroyImage(FxState.AaA);
    DestroyImage(FxState.AaB);
    DestroyImage(FxState.UpA);
    DestroyImage(FxState.UpB);
    DestroyImage(FxState.Dummy);
    FxState = {};
}

} // namespace SplatPortEngine::Renderer::Vulkan::PresentFx
