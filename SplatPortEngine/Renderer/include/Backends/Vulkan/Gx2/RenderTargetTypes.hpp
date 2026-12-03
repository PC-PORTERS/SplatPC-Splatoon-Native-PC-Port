#pragma once

#include "Backends/Vulkan/Gx2/RenderFormatTypes.hpp"

#include <array>
#include <cstdint>
#include <map>
#include <utility>

namespace SplatPortEngine::Renderer::Backends::Gx2 {

using ColorImageKey = std::array<uint32_t, 9>;
using TextureKey = std::pair<uintptr_t, std::array<uint32_t, 0x88 / 4>>;

struct DepthTarget;

struct ColorTarget {
    ::SplatPortEngine::Renderer::Vulkan::Image Img{};
    TexObject Tex{};
    uint32_t Width{0};
    uint32_t Height{0};
    uint32_t Gx2Format{0};
    VkFormatInfo Fmt{};
    uint32_t Id{0};
    bool PendingClear{false};
    VkClearColorValue PendingClearColor{};
    DepthTarget* DepthAliasSource{nullptr};
    uint64_t DepthAliasSrcGen{0};
    uint64_t DepthAliasDstGen{0};
};

struct DepthTarget {
    ::SplatPortEngine::Renderer::Vulkan::Image Img{};
    TexObject Tex{};
    uint32_t Width{0};
    uint32_t Height{0};
    uint32_t Gx2Format{0};
    VkFormat Format{VK_FORMAT_D32_SFLOAT};
    bool Stencil{false};
    uint32_t Id{0};
    bool PendingDepthClear{false};
    bool PendingStencilClear{false};
    float PendingClearDepth{0.0f};
    uint32_t PendingClearStencil{0};
};

struct AliasWatch {
    const ::SplatPortEngine::Renderer::Vulkan::Image* Img{nullptr};
    const bool* PendingA{nullptr};
    const bool* PendingB{nullptr};
    uint64_t Gen{0};
};

struct TextureEntry {
    ::SplatPortEngine::Renderer::Vulkan::Image Img{};
    TexObject Tex{};
    bool Created{false};
    uint32_t ImageAddr{0};
    uint32_t ImageSize{0};
    uint32_t Width{0};
    uint32_t Height{0};
    uint32_t Layers{1};
    uint32_t Format{0};
    uint32_t MipLevels{1};
    uint64_t ContentHash{0};
    uint64_t Written{0};
    bool HashValid{false};
    bool Verify{false};

    std::map<uint32_t, uint64_t> CopiedSources;
    std::vector<ColorTarget*> AliasSliceColors;
    std::vector<AliasWatch> AliasWatches;
    bool AliasWatchesValid{false};
    uint64_t CopiedDestination{0};
    std::vector<const std::map<ColorImageKey, ColorTarget>::value_type*> ColorCandidates;
    std::vector<const std::map<ColorImageKey, DepthTarget>::value_type*> DepthCandidates;
    uint64_t ColorRevision{UINT64_MAX};
    uint64_t DepthRevision{UINT64_MAX};
    bool NoColorAlias{false};
    bool NoDepthAlias{false};
};

} // namespace SplatPortEngine::Renderer::Backends::Gx2
