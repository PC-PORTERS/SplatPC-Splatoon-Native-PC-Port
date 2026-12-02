#include "WeatherState.hpp"

#include <algorithm>
#include <cstring>

namespace SplatPortEngine::Mods::Atmosphere {

bool DispatchComputePass(WeatherRuntimeState& State, VkCommandBuffer Cmd, VkPipeline Pipeline, const WeatherBind& Bind,
                         const WeatherParams& Params, uint32_t GroupsX, uint32_t GroupsY, uint32_t GroupsZ) {
    const VkUploadSpan Uniform = AllocateUploadSpan(State.UploadRing, sizeof(WeatherParams), GetMinUboAlignment());
    if (!Uniform.Data) return false;
    std::memcpy(Uniform.Data, &Params, sizeof(Params));

    const VkDescriptorSet Set = BuildWeatherDescriptorSet(State, Bind, Uniform);
    if (!Set) return false;

    CmdMemoryBarrierCompute(Cmd);
    vkCmdBindPipeline(Cmd, VK_PIPELINE_BIND_POINT_COMPUTE, Pipeline);
    vkCmdBindDescriptorSets(Cmd, VK_PIPELINE_BIND_POINT_COMPUTE, State.Pipes.Layout, 0u, 1u, &Set, 0u, nullptr);
    vkCmdDispatch(Cmd, GroupsX, GroupsY, GroupsZ);
    return true;
}

void RunStaticAndSkyUpdates(WeatherRuntimeState& State, VkCommandBuffer Cmd, const WeatherParams& Params,
                            const AtmosphereSettings& Settings, uint32_t Width, uint32_t Height) {
    for (VkImageResource* Img :
         {&State.Images.TransmittanceLut, &State.Images.MultiScatterLut, &State.Images.SkyViewLut,
          &State.Images.ShapeNoise, &State.Images.DetailNoise, &State.Images.Dummy2D, &State.Images.Dummy3D,
          &State.Images.DummyStorage2D, &State.Images.DummyStorage3D, &State.Images.Hist}) {
        EnsureImageGeneralLayout(Cmd, *Img);
    }

    if (!State.StaticReady) {
        WeatherBind TransBind{};
        TransBind.Images[static_cast<uint32_t>(WeatherBinding::Out2D)] = &State.Images.TransmittanceLut;
        DispatchComputePass(State, Cmd, State.Pipes.Transmittance, TransBind, Params, 256u / 8u, 64u / 8u, 1u);

        WeatherBind MultiBind{};
        MultiBind.Images[static_cast<uint32_t>(WeatherBinding::Transmittance)] = &State.Images.TransmittanceLut;
        MultiBind.Images[static_cast<uint32_t>(WeatherBinding::Out2D)] = &State.Images.MultiScatterLut;
        DispatchComputePass(State, Cmd, State.Pipes.MultiScatter, MultiBind, Params, 32u / 8u, 32u / 8u, 1u);

        WeatherParams NoiseParams = Params;
        NoiseParams.Effects[0] = 0.0f;
        WeatherBind ShapeBind{};
        ShapeBind.Images[static_cast<uint32_t>(WeatherBinding::Out3D)] = &State.Images.ShapeNoise;
        DispatchComputePass(State, Cmd, State.Pipes.Noise, ShapeBind, NoiseParams, 128u / 4u, 128u / 4u, 128u / 4u);

        NoiseParams.Effects[0] = 1.0f;
        WeatherBind DetailBind{};
        DetailBind.Images[static_cast<uint32_t>(WeatherBinding::Out3D)] = &State.Images.DetailNoise;
        DispatchComputePass(State, Cmd, State.Pipes.Noise, DetailBind, NoiseParams, 32u / 4u, 32u / 4u, 32u / 4u);

        State.StaticReady = true;
    }

    WeatherBind SvBind{};
    SvBind.Images[static_cast<uint32_t>(WeatherBinding::Transmittance)] = &State.Images.TransmittanceLut;
    SvBind.Images[static_cast<uint32_t>(WeatherBinding::MultiScatter)] = &State.Images.MultiScatterLut;
    SvBind.Images[static_cast<uint32_t>(WeatherBinding::Out2D)] = &State.Images.SkyViewLut;
    DispatchComputePass(State, Cmd, State.Pipes.SkyView, SvBind, Params, 192u / 8u, 216u / 8u, 1u);
    State.SkyViewReady = true;

    const int Quality = std::clamp(Settings.Quality, 1, 3);
    const uint32_t DomeW = Quality == 1 ? 1024u : Quality == 2 ? 2048u : 4096u;
    const uint32_t Grid = Quality >= 3 ? 8u : 4u;
    constexpr VkImageUsageFlags StorageSampled = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT;

    if (Quality != State.DomeQuality || State.Images.CloudDome.Handle == VK_NULL_HANDLE) {
        if (!CreateImageResource(State.Images.CloudDome, VK_IMAGE_TYPE_2D, VK_FORMAT_R16G16B16A16_SFLOAT, DomeW,
                                 DomeW / 4u, 1u, StorageSampled)) {
            return;
        }
        EnsureImageGeneralLayout(Cmd, State.Images.CloudDome);
        State.DomeQuality = Quality;
        State.DomeFrames = 0u;
    }

    WeatherParams DomeParams = Params;
    FillWeatherParams(DomeParams, State, {}, EnvLightEngine::GetSkyState(), Settings, Width, Height, false);
    DomeParams.Clouds[2] = static_cast<float>(State.DomeFrames);

    WeatherBind DomeBind{};
    DomeBind.Images[static_cast<uint32_t>(WeatherBinding::Transmittance)] = &State.Images.TransmittanceLut;
    DomeBind.Images[static_cast<uint32_t>(WeatherBinding::SkyView)] = &State.Images.SkyViewLut;
    DomeBind.Images[static_cast<uint32_t>(WeatherBinding::Shape)] = &State.Images.ShapeNoise;
    DomeBind.Images[static_cast<uint32_t>(WeatherBinding::Detail)] = &State.Images.DetailNoise;
    DomeBind.Images[static_cast<uint32_t>(WeatherBinding::DomeImage)] = &State.Images.CloudDome;
    DispatchComputePass(State, Cmd, State.Pipes.DomePass, DomeBind, DomeParams, (DomeW / Grid + 7u) / 8u,
                        (DomeW / 4u / Grid + 7u) / 8u, 1u);
    ++State.DomeFrames;
}

void RunBloomChain(WeatherRuntimeState& State, VkCommandBuffer Cmd, const WeatherParams& BaseParams, uint32_t Width,
                   uint32_t Height, VkImageView ColorView) {
    constexpr VkImageUsageFlags Usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT;
    for (int I = 0; I < 5; ++I) {
        const uint32_t Bw = std::max(1u, Width >> (I + 1));
        const uint32_t Bh = std::max(1u, Height >> (I + 1));
        if (!CreateImageResource(State.Images.Bloom[I], VK_IMAGE_TYPE_2D, VK_FORMAT_R16G16B16A16_SFLOAT, Bw, Bh, 1u,
                                 Usage)) {
            return;
        }
        EnsureImageGeneralLayout(Cmd, State.Images.Bloom[I]);
        if (I < 4) {
            if (!CreateImageResource(State.Images.BloomUp[I], VK_IMAGE_TYPE_2D, VK_FORMAT_R16G16B16A16_SFLOAT, Bw, Bh,
                                     1u, Usage)) {
                return;
            }
            EnsureImageGeneralLayout(Cmd, State.Images.BloomUp[I]);
        }
    }

    WeatherParams Bp = BaseParams;
    const VkImageResource* From = nullptr;
    for (int I = 0; I < 5; ++I) {
        Bp.Effects[0] = (I == 0) ? 0.0f : 1.0f;
        WeatherBind Bind{};
        if (I == 0)
            Bind.ExternalColorView = ColorView;
        else
            Bind.Images[static_cast<uint32_t>(WeatherBinding::Color)] = From;
        Bind.Images[static_cast<uint32_t>(WeatherBinding::Out2D)] = &State.Images.Bloom[I];
        DispatchComputePass(State, Cmd, State.Pipes.BloomPass, Bind, Bp, (State.Images.Bloom[I].Width + 7u) / 8u,
                            (State.Images.Bloom[I].Height + 7u) / 8u, 1u);
        From = &State.Images.Bloom[I];
    }

    Bp.Effects[0] = 2.0f;
    for (int I = 3; I >= 0; --I) {
        WeatherBind Bind{};
        Bind.Images[static_cast<uint32_t>(WeatherBinding::Color)] = From;
        Bind.Images[static_cast<uint32_t>(WeatherBinding::RaysTexture)] = &State.Images.Bloom[I];
        Bind.Images[static_cast<uint32_t>(WeatherBinding::Out2D)] = &State.Images.BloomUp[I];
        DispatchComputePass(State, Cmd, State.Pipes.BloomPass, Bind, Bp, (State.Images.BloomUp[I].Width + 7u) / 8u,
                            (State.Images.BloomUp[I].Height + 7u) / 8u, 1u);
        From = &State.Images.BloomUp[I];
    }
}

bool UploadPendingRainCover(WeatherRuntimeState& State, VkCommandBuffer Cmd) {
    if (!State.CoverPendingUpload) return false;
    State.CoverPendingUpload = false;
    const RainCover& Cover = State.PendingCover;
    if (Cover.Size < 4u || Cover.Size > 2048u || Cover.Heights.size() != size_t(Cover.Size) * Cover.Size) return false;

    if (!CreateImageResource(State.Images.Cover, VK_IMAGE_TYPE_2D, VK_FORMAT_R32_SFLOAT, Cover.Size, Cover.Size, 1u,
                             VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT)) {
        return false;
    }
    EnsureImageGeneralLayout(Cmd, State.Images.Cover);

    const VkDeviceSize Bytes = Cover.Heights.size() * sizeof(float);
    const VkUploadSpan Span = AllocateUploadSpan(State.UploadRing, Bytes, 16u);
    if (!Span.Data) return false;
    std::memcpy(Span.Data, Cover.Heights.data(), Bytes);

    VkBufferImageCopy Copy{};
    Copy.bufferOffset = Span.Offset;
    Copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0u, 0u, 1u};
    Copy.imageExtent = {Cover.Size, Cover.Size, 1u};

    CmdMemoryBarrier(Cmd, VK_ACCESS_HOST_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_HOST_BIT,
                     VK_PIPELINE_STAGE_TRANSFER_BIT);
    vkCmdCopyBufferToImage(Cmd, Span.Buffer, State.Images.Cover.Handle, VK_IMAGE_LAYOUT_GENERAL, 1u, &Copy);
    State.CoverMapping = Cover.Mapping;
    State.PendingCover = {};
    return true;
}

} // namespace SplatPortEngine::Mods::Atmosphere
