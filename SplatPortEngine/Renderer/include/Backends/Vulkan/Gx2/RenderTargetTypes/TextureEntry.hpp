#pragma once

#include "Backends/Vulkan/Gx2/RenderTargetTypes/ColorTarget.hpp"
#include "Backends/Vulkan/Gx2/RenderTargetTypes/DepthTarget.hpp"
#include "Backends/Vulkan/Gx2/RenderTargetTypes/AliasWatch.hpp"

#include <array>
#include <cstdint>
#include <map>
#include <utility>
#include <vector>

namespace SplatPortEngine::Renderer::Backends::Gx2 {

using ColorImageKey = std::array<uint32_t, 9>;
using TextureKey = std::pair<uintptr_t, std::array<uint32_t, 0x88 / 4>>;

enum class DirectAliasKind : uint8_t { None = 0, Color, Depth };

struct TextureEntry {
    ::SplatPortEngine::Renderer::Vulkan::Image Img{};
    TexObject Tex{};
    bool Created{false};
    uint32_t ImageAddr{0};
    uint32_t ImageSize{0};
    uint32_t MipAddr{0};
    uint32_t MipSize{0};
    uint32_t Width{0};
    uint32_t Height{0};
    uint32_t Layers{1};
    uint32_t Format{0};
    uint32_t MipLevels{1};
    uint64_t ContentHash{0};
    uint64_t Written{0};
    uint64_t InvalidateStamp{0};
    uint64_t InvalidateGen{0};
    uint64_t GuestWriteSeq{0};
    uint64_t GuestWriteGen{0};
    bool HashValid{false};
    bool Verify{false};
    bool GuestWriteTracked{false};
    std::array<uint8_t, 0x14> CachedRegsSlice{};
    std::array<uint32_t, 7> CachedTexRegs{};
    uint32_t CachedWord4{0};
    bool HasMeta{false};

    std::map<uint32_t, uint64_t> CopiedSources;
    std::vector<ColorTarget*> AliasSliceColors;
    std::vector<AliasWatch> AliasWatches;
    bool AliasWatchesValid{false};
    uint64_t CopiedDestination{0};
    std::vector<const std::map<ColorImageKey, ColorTarget>::value_type*> ColorCandidates;
    std::vector<const std::map<ColorImageKey, DepthTarget>::value_type*> DepthCandidates;
    uint64_t ColorRevision{UINT64_MAX};
    uint64_t DepthRevision{UINT64_MAX};
    uint64_t ColorBucketRev{0};
    uint64_t DepthBucketRev{0};
    uint32_t AliasImageAddr{0};
    uint32_t DirectAliasSwizzle{0};
    DirectAliasKind DirectAlias{DirectAliasKind::None};
    ColorTarget* DirectColorTarget{nullptr};
    DepthTarget* DirectDepthTarget{nullptr};
    TexObject* DirectAliasTex{nullptr};
    bool NoColorAlias{false};
    bool NoDepthAlias{false};
};

} // namespace SplatPortEngine::Renderer::Backends::Gx2
