#pragma once

#include "Backends/Vulkan/VkImages.hpp"

#include <array>
#include <cstdint>

namespace SplatPortEngine::Renderer::Backends::Gx2 {

struct CachedStageImageWrite {
    VkSampler Sampler{VK_NULL_HANDLE};
    VkImageView View{VK_NULL_HANDLE};
    ::SplatPortEngine::Renderer::Vulkan::Image* ReadImage{nullptr};
    VkPipelineStageFlags2 ReadStage{0};
    uint32_t Binding{0};
};

struct CachedStageTextures {
    bool Valid{false};
    uint64_t TexGen{0};
    uint64_t SamplerGen{0};
    uint64_t TexInvGen{0};
    uint64_t ColorRev{0};
    uint64_t DepthRev{0};
    uint64_t ImgWriteGen{0};
    uint64_t TexBuildId{0};
    uint64_t TexWriteHash{0};
    uint32_t Count{0};
    std::array<CachedStageImageWrite, 18> Images{};
};

} // namespace SplatPortEngine::Renderer::Backends::Gx2
