#pragma once

#include "SplatModApi.hpp"
#include "WeatherCollision.hpp"
#include "VkResources.hpp"

#include <cstdint>

namespace SplatPortEngine::Mods::Atmosphere {

enum class WeatherBinding : uint32_t {
    Uniform = 0,
    Transmittance = 1,
    MultiScatter = 2,
    SkyView = 3,
    Shape = 4,
    Detail = 5,
    Dome = 6,
    Depth = 7,
    Color = 8,
    Cover = 9,
    Out2D = 10,
    Out3D = 11,
    DomeImage = 12,
    RaysTexture = 13,
    Ao = 14,
    Bloom0 = 15,
    Bloom1 = 16,
    Bloom2 = 17,
    Bloom3 = 18,
    Bloom4 = 19,
    ToneMap = 20,
    Count = 21,
};

struct WeatherBind {
    const VkImageResource* Images[static_cast<uint32_t>(WeatherBinding::Count)]{};
    VkImageView ExternalDepthView{VK_NULL_HANDLE};
    VkImageView ExternalColorView{VK_NULL_HANDLE};
};

class WeatherRenderer {
public:
    static void OnInit(const SplatModVulkanContext* Context, void* User);
    static bool OnPreDraw(const SplatModDrawInfo* Draw, void* User);
    static void OnPostDraw(const SplatModDrawInfo* Draw, void* User);
    static void OnPostProcess(const SplatModPostProcessInfo* Info, void* User);
    static void OnShutdown(void* User);
    static bool SetRainCover(const RainCover& Cover);
};

} // namespace SplatPortEngine::Mods::Atmosphere
