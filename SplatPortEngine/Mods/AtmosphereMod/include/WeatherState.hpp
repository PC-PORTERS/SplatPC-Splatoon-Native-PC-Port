#pragma once

#include "EnvLight.hpp"
#include "Settings.hpp"
#include "WeatherMath.hpp"
#include "WeatherRenderer.hpp"

#include <array>
#include <future>
#include <map>
#include <vector>

namespace SplatPortEngine::Mods::Atmosphere {

struct WeatherPipelineSet {
    VkDescriptorSetLayout SetLayout{VK_NULL_HANDLE};
    VkPipelineLayout Layout{VK_NULL_HANDLE};
    VkPipeline Transmittance{VK_NULL_HANDLE};
    VkPipeline MultiScatter{VK_NULL_HANDLE};
    VkPipeline SkyView{VK_NULL_HANDLE};
    VkPipeline Noise{VK_NULL_HANDLE};
    VkPipeline DomePass{VK_NULL_HANDLE};
    VkPipeline RaysPass{VK_NULL_HANDLE};
    VkPipeline Composite{VK_NULL_HANDLE};
    VkPipeline AoPass{VK_NULL_HANDLE};
    VkPipeline BloomPass{VK_NULL_HANDLE};
    VkPipeline TaaPass{VK_NULL_HANDLE};
    VkPipeline HistPass{VK_NULL_HANDLE};
    VkPipeline CurvePass{VK_NULL_HANDLE};
    VkSampler SamplerLinear{VK_NULL_HANDLE};
    VkSampler SamplerRepeat{VK_NULL_HANDLE};
    VkSampler SamplerNearest{VK_NULL_HANDLE};
    VkSampler SamplerDome{VK_NULL_HANDLE};
    std::vector<VkShaderModule> OwnedModules;
    std::map<VkFormat, VkPipeline> RainPipelines;
    std::map<std::array<uint32_t, 10>, VkPipeline> SkyPipelines;
    static constexpr uint32_t PoolCount = 8u;
    VkDescriptorPool Pools[PoolCount]{};
    uint32_t PoolCursor{0u};
};

struct WeatherImageSet {
    VkImageResource TransmittanceLut{};
    VkImageResource MultiScatterLut{};
    VkImageResource SkyViewLut{};
    VkImageResource ShapeNoise{};
    VkImageResource DetailNoise{};
    VkImageResource CloudDome{};
    VkImageResource Dummy2D{};
    VkImageResource Dummy3D{};
    VkImageResource DummyStorage2D{};
    VkImageResource DummyStorage3D{};
    VkImageResource SceneCopy{};
    VkImageResource Result{};
    VkImageResource Rays{};
    VkImageResource Cover{};
    VkImageResource Ao{};
    VkImageResource Bloom[5]{};
    VkImageResource BloomUp[4]{};
    VkImageResource History{};
    VkImageResource NextHistory{};
    VkImageResource TaaOut{};
    VkImageResource Hist{};
    VkImageResource Curve{};
};

struct WeatherRuntimeState {
    WeatherPipelineSet Pipes{};
    WeatherImageSet Images{};
    VkUploadRing UploadRing{};
    std::map<uint64_t, VkImageView> ExternalViews;
    std::future<RainCover> CoverLoading;
    std::array<float, 4> CoverMapping{};
    WeatherRuntimeState& GetWeatherState();
    CameraState PrevCamera{};
    CameraState LastCamera{};
    uint64_t FrameIndex{0};
    uint64_t DomeFrames{0};
    uint32_t WorldDraws{0};
    int DomeQuality{0};
    int LastSceneType{-2};
    int LastSceneId{-2};
    bool Initialized{false};
    bool Failed{false};
    bool StaticReady{false};
    bool SkyViewReady{false};
    bool CurveValid{false};
    bool HistCleared{false};
    bool HistoryValid{false};
    bool CoverStarted{false};
    bool CoverPendingUpload{false};
    bool HasLastCamera{false};
    RainCover PendingCover{};
};

WeatherRuntimeState& GetWeatherState();
bool PrepareWeatherPipelines(WeatherRuntimeState& State);
void DestroyWeatherPipelines(WeatherRuntimeState& State);
void BeginDescriptorPoolFrame(WeatherRuntimeState& State);
VkDescriptorSet BuildWeatherDescriptorSet(WeatherRuntimeState& State, const WeatherBind& Bind,
                                          const VkUploadSpan& Uniform);
VkPipeline GetOrCreateRainPipeline(WeatherRuntimeState& State, VkFormat Format);
VkPipeline GetOrCreateSkyPipeline(WeatherRuntimeState& State, const uint32_t* Colors, uint32_t DepthFormat,
                                  bool Stencil);
bool FindCameraFromBlocks(const uint8_t* Mem, const uint32_t* Addrs, const uint32_t* Sizes, CameraState& Out);
void ApplyCameraDepthRange(CameraState& Camera, float MinZ, float MaxZ, uint32_t DepthFunc);
bool TryDrawSkyReplacement(WeatherRuntimeState& State, const SplatModDrawInfo& Draw);
VkImageView GetOrCreateExternalView(WeatherRuntimeState& State, VkImage Image, VkFormat Format,
                                    VkImageAspectFlags Aspect);

void FillWeatherParams(WeatherParams& Params, const WeatherRuntimeState& State, const CameraState& Camera,
                       const SkyState& Sky, const AtmosphereSettings& Settings, uint32_t Width, uint32_t Height,
                       bool IsUnormSrgb);
bool DispatchComputePass(WeatherRuntimeState& State, VkCommandBuffer Cmd, VkPipeline Pipeline, const WeatherBind& Bind,
                         const WeatherParams& Params, uint32_t GroupsX, uint32_t GroupsY, uint32_t GroupsZ);
void RunStaticAndSkyUpdates(WeatherRuntimeState& State, VkCommandBuffer Cmd, const WeatherParams& Params,
                            const AtmosphereSettings& Settings, uint32_t Width, uint32_t Height);
void RunBloomChain(WeatherRuntimeState& State, VkCommandBuffer Cmd, const WeatherParams& BaseParams, uint32_t Width,
                   uint32_t Height);
bool UploadPendingRainCover(WeatherRuntimeState& State, VkCommandBuffer Cmd);

} // namespace SplatPortEngine::Mods::Atmosphere
