#include "Log.hpp"
#include "ShaderCompiler.hpp"
#include "Utils/Math.hpp"
#include "WeatherState.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

namespace SplatPortEngine::Mods::Atmosphere {

static WeatherRuntimeState RuntimeState{};

WeatherRuntimeState& GetWeatherState() {
    return RuntimeState;
}

static bool IsUnormColorFormat(VkFormat Format) {
    return Format == VK_FORMAT_R8G8B8A8_UNORM || Format == VK_FORMAT_B8G8R8A8_UNORM ||
           Format == VK_FORMAT_A2B10G10R10_UNORM_PACK32 || Format == VK_FORMAT_A2R10G10B10_UNORM_PACK32;
}

void WeatherRenderer::OnInit(const SplatModVulkanContext* Context, void*) {
    if (!Context || !InitVulkanLoader(*Context)) {
        RuntimeState.Failed = true;
        return;
    }
    RuntimeState.Initialized = true;
    LogInfo("weather", "AtmosphereMod Vulkan hooks initialized");
}

bool WeatherRenderer::OnPreDraw(const SplatModDrawInfo* Draw, void*) {
    if (!Draw) return false;
    static const bool AtmosphereOff = !GetEnvFlag("SPLATPORT_ATMOSPHERE", true);
    static const bool ReplaceSky = GetEnvFlag("SPLATPORT_SKY", true);
    if (AtmosphereOff || !ReplaceSky || SettingsStore::ActiveShaderQuality() <= 0) return false;
    return TryDrawSkyReplacement(RuntimeState, *Draw);
}

void WeatherRenderer::OnPostDraw(const SplatModDrawInfo* Draw, void*) {
    if (!Draw || !Draw->has_active_depth) return;
    ++RuntimeState.WorldDraws;
    CameraState Cam{};
    if (FindCameraFromBlocks(Draw->mem, Draw->vs_uniform_addrs, Draw->vs_uniform_sizes, Cam)) {
        ApplyCameraDepthRange(Cam, Draw->depth_range_min, Draw->depth_range_max, Draw->depth_func);
        RuntimeState.LastCamera = Cam;
        RuntimeState.HasLastCamera = true;
    }
}

bool WeatherRenderer::SetRainCover(const RainCover& Cover) {
    if (Cover.Size < 4u || Cover.Size > 2048u || Cover.Heights.size() != size_t(Cover.Size) * Cover.Size) {
        return false;
    }
    RuntimeState.PendingCover = Cover;
    RuntimeState.CoverPendingUpload = true;
    return true;
}

void WeatherRenderer::OnPostProcess(const SplatModPostProcessInfo* Info, void*) {
    if (!Info || !Info->command_buffer || !Info->color_image || !Info->depth_image || !Info->depth_format ||
        !Info->width || !Info->height) {
        return;
    }
    if (!RuntimeState.Initialized || RuntimeState.Failed) return;

    static const bool AtmosphereOff = !GetEnvFlag("SPLATPORT_ATMOSPHERE", true);
    if (AtmosphereOff || SettingsStore::ActiveShaderQuality() <= 0) return;

    const SkyState Sky = EnvLightEngine::GetSkyState();
    const uint32_t Draws = RuntimeState.WorldDraws;
    RuntimeState.WorldDraws = 0u;
    if (!Sky.Active || Draws < 2u || !SceneColorExtent(Info->width, Info->height, Sky.Plaza)) {
        RuntimeState.HasLastCamera = false;
        return;
    }

    if (!PrepareWeatherPipelines(RuntimeState)) return;

    const VkCommandBuffer Cmd = reinterpret_cast<VkCommandBuffer>(Info->command_buffer);
    const VkImage ColorImage = reinterpret_cast<VkImage>(Info->color_image);
    const VkFormat ColorFormat = static_cast<VkFormat>(Info->color_format);
    const uint32_t W = Info->width;
    const uint32_t H = Info->height;

    const VkImageView ColorView =
        Info->color_view ? reinterpret_cast<VkImageView>(Info->color_view)
                         : GetOrCreateExternalView(RuntimeState, ColorImage, ColorFormat, VK_IMAGE_ASPECT_COLOR_BIT);
    const VkImageView DepthView =
        Info->depth_view
            ? reinterpret_cast<VkImageView>(Info->depth_view)
            : GetOrCreateExternalView(RuntimeState, reinterpret_cast<VkImage>(Info->depth_image),
                                      static_cast<VkFormat>(Info->depth_format), VK_IMAGE_ASPECT_DEPTH_BIT);
    if (ColorView == VK_NULL_HANDLE || DepthView == VK_NULL_HANDLE) {
        RuntimeState.HasLastCamera = false;
        return;
    }

    CameraState Camera{};
    const bool GotCamera = FindCameraFromBlocks(Info->mem, Info->vs_uniform_addrs, Info->vs_uniform_sizes, Camera);
    if (GotCamera) {
        ApplyCameraDepthRange(Camera, Info->depth_range_min, Info->depth_range_max, Info->depth_func);
    } else if (RuntimeState.HasLastCamera) {
        Camera = RuntimeState.LastCamera;
    } else {
        RuntimeState.HasLastCamera = false;
        return;
    }
    RuntimeState.HasLastCamera = false;
    if (!std::isfinite(Camera.DepthRange[0]) || !std::isfinite(Camera.DepthRange[1]) ||
        std::abs(Camera.DepthRange[1] - Camera.DepthRange[0]) < 1e-6f) {
        return;
    }

    if (!RuntimeState.CoverStarted) {
        RuntimeState.CoverStarted = true;
        RuntimeState.CoverLoading = std::async(std::launch::async, LoadPlazaRainCover);
    }
    if (RuntimeState.CoverLoading.valid() &&
        RuntimeState.CoverLoading.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        SetRainCover(RuntimeState.CoverLoading.get());
    }

    if (Sky.SceneType != RuntimeState.LastSceneType || Sky.SceneId != RuntimeState.LastSceneId) {
        RuntimeState.HistoryValid = false;
        RuntimeState.CurveValid = false;
        RuntimeState.LastSceneType = Sky.SceneType;
        RuntimeState.LastSceneId = Sky.SceneId;
    }

    BeginUploadFrame(RuntimeState.UploadRing);
    BeginDescriptorPoolFrame(RuntimeState);
    UploadPendingRainCover(RuntimeState, Cmd);

    const AtmosphereSettings Settings = SettingsStore::Get();

    constexpr VkImageUsageFlags TargetUsage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT |
                                              VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                                              VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    if (!CreateImageResource(RuntimeState.Images.Result, VK_IMAGE_TYPE_2D, VK_FORMAT_R16G16B16A16_SFLOAT, W, H, 1u,
                             TargetUsage)) {
        return;
    }
    EnsureImageGeneralLayout(Cmd, RuntimeState.Images.Result);

    const bool UnormSrgb = IsUnormColorFormat(ColorFormat);
    WeatherParams Params{};
    FillWeatherParams(Params, RuntimeState, Camera, Sky, Settings, W, H, UnormSrgb);
    RunStaticAndSkyUpdates(RuntimeState, Cmd, Params, Settings, W, H);
    ++RuntimeState.FrameIndex;
    FillWeatherParams(Params, RuntimeState, Camera, Sky, Settings, W, H, UnormSrgb);

    if (Params.DepthRange[2] > 0.0f) RunBloomChain(RuntimeState, Cmd, Params, W, H, ColorView);

    const bool DepthReady = true;
    const bool Rays = Settings.SunRays && Sky.SunElevation > -1.5f && Sky.Rain < 0.6f;

    if (Rays &&
        CreateImageResource(RuntimeState.Images.Rays, VK_IMAGE_TYPE_2D, VK_FORMAT_R16G16B16A16_SFLOAT, (W + 1u) / 2u,
                            (H + 1u) / 2u, 1u, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT)) {
        EnsureImageGeneralLayout(Cmd, RuntimeState.Images.Rays);
        WeatherBind Rb{};
        Rb.ExternalDepthView = DepthView;
        Rb.Images[static_cast<uint32_t>(WeatherBinding::Dome)] = &RuntimeState.Images.CloudDome;
        Rb.Images[static_cast<uint32_t>(WeatherBinding::Out2D)] = &RuntimeState.Images.Rays;
        Rb.Images[static_cast<uint32_t>(WeatherBinding::Shape)] = &RuntimeState.Images.ShapeNoise;
        Rb.Images[static_cast<uint32_t>(WeatherBinding::Detail)] = &RuntimeState.Images.DetailNoise;
        DispatchComputePass(RuntimeState, Cmd, RuntimeState.Pipes.RaysPass, Rb, Params,
                            (RuntimeState.Images.Rays.Width + 7u) / 8u, (RuntimeState.Images.Rays.Height + 7u) / 8u,
                            1u);
    }

    if (DepthReady && Params.DepthRange[3] > 0.0f &&
        CreateImageResource(RuntimeState.Images.Ao, VK_IMAGE_TYPE_2D, VK_FORMAT_R16G16B16A16_SFLOAT, (W + 1u) / 2u,
                            (H + 1u) / 2u, 1u, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT)) {
        EnsureImageGeneralLayout(Cmd, RuntimeState.Images.Ao);
        WeatherBind Ab{};
        Ab.ExternalDepthView = DepthView;
        Ab.Images[static_cast<uint32_t>(WeatherBinding::Out2D)] = &RuntimeState.Images.Ao;
        DispatchComputePass(RuntimeState, Cmd, RuntimeState.Pipes.AoPass, Ab, Params,
                            (RuntimeState.Images.Ao.Width + 7u) / 8u, (RuntimeState.Images.Ao.Height + 7u) / 8u, 1u);
    }

    WeatherBind Comp{};
    Comp.Images[static_cast<uint32_t>(WeatherBinding::Transmittance)] = &RuntimeState.Images.TransmittanceLut;
    Comp.Images[static_cast<uint32_t>(WeatherBinding::Shape)] = &RuntimeState.Images.ShapeNoise;
    Comp.Images[static_cast<uint32_t>(WeatherBinding::Detail)] = &RuntimeState.Images.DetailNoise;
    Comp.ExternalDepthView = DepthView;
    Comp.ExternalColorView = ColorView;
    Comp.Images[static_cast<uint32_t>(WeatherBinding::Cover)] =
        RuntimeState.Images.Cover.Handle ? &RuntimeState.Images.Cover : nullptr;
    Comp.Images[static_cast<uint32_t>(WeatherBinding::Out2D)] = &RuntimeState.Images.Result;
    Comp.Images[static_cast<uint32_t>(WeatherBinding::RaysTexture)] = Rays ? &RuntimeState.Images.Rays : nullptr;
    Comp.Images[static_cast<uint32_t>(WeatherBinding::Ao)] =
        (DepthReady && Params.DepthRange[3] > 0.0f) ? &RuntimeState.Images.Ao : nullptr;
    Comp.Images[static_cast<uint32_t>(WeatherBinding::SkyView)] = &RuntimeState.Images.SkyViewLut;
    Comp.Images[static_cast<uint32_t>(WeatherBinding::Dome)] = &RuntimeState.Images.CloudDome;
    Comp.Images[static_cast<uint32_t>(WeatherBinding::Bloom0)] =
        (Params.DepthRange[2] > 0.0f && RuntimeState.Images.BloomUp[0].Handle) ? &RuntimeState.Images.BloomUp[0]
                                                                               : nullptr;
    Comp.Images[static_cast<uint32_t>(WeatherBinding::DomeImage)] = &RuntimeState.Images.Hist;
    if (!Rays) Params.Effects[0] = 0.0f;

    DispatchComputePass(RuntimeState, Cmd, RuntimeState.Pipes.Composite, Comp, Params, (W + 7u) / 8u, (H + 7u) / 8u,
                        1u);

    CmdMemoryBarrier(Cmd, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT,
                     VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                     VK_PIPELINE_STAGE_TRANSFER_BIT);
    VkImageBlit Blit{};
    Blit.srcSubresource = Blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0u, 0u, 1u};
    Blit.srcOffsets[1] = Blit.dstOffsets[1] = {static_cast<int32_t>(W), static_cast<int32_t>(H), 1};
    vkCmdBlitImage(Cmd, RuntimeState.Images.Result.Handle, VK_IMAGE_LAYOUT_GENERAL, ColorImage, VK_IMAGE_LAYOUT_GENERAL,
                   1u, &Blit, VK_FILTER_NEAREST);
}

} // namespace SplatPortEngine::Mods::Atmosphere
