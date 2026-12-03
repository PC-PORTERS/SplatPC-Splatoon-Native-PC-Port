#pragma once

#include "Gx2/Pm4State.hpp"
#include "Backends/Vulkan/Gx2/RenderContextTypes.hpp"
#include "Backends/Vulkan/Gx2/RenderQueryTypes.hpp"
#include "Backends/Vulkan/Gx2/RenderRasterTypes.hpp"
#include "Backends/Vulkan/Gx2/RenderTextureCacheTypes.hpp"

#include <array>
#include <cstdint>
#include <map>
#include <unordered_map>
#include <vector>

namespace SplatPortEngine::Renderer::Backends::Gx2 {

struct TextureAddressRange {
    uint32_t ImageAddr{0};
    uint32_t ImageEnd{0};
    uint32_t MipAddr{0};
    uint32_t MipEnd{0};
    TextureEntry* Entry{nullptr};
};

struct BoundAliasMemo {
    uint32_t Image{0};
    uint64_t ColorRev{UINT64_MAX};
    uint64_t DepthRev{UINT64_MAX};
    uint64_t ImgGen{0};
    bool IsPlain{false};
};

struct RenderState {
    uint64_t NextFetchRevision{1};
    VkExtent2D DisplayExtent{1280, 720};
    std::map<ColorImageKey, ColorTarget> CbMap;
    std::map<ColorImageKey, DepthTarget> DepthMap;
    std::map<TextureKey, TextureEntry> TexMap;

    uint64_t ColorViewRevision{0};
    uint64_t DepthViewRevision{0};
    uint64_t EffectiveColorRevision() const noexcept { return ColorViewRevision + CbMap.size(); }
    uint64_t EffectiveDepthRevision() const noexcept { return DepthViewRevision + DepthMap.size(); }

    std::array<TextureEntryCache, 96> TextureEntries{};
    std::array<TextureEntryCache, 256> TextureEntryMru{};
    std::unordered_map<TextureEntryIndexKey, TextureEntry*, TextureEntryIndexHash> TextureEntryIndex;
    std::vector<TextureAddressRange> TexAddrIndex;
    size_t TexAddrIndexedCount{0};
    std::array<BoundAliasMemo, 96> BoundAliasMemoEntries{};

    uint32_t NextObjectId{1};
    std::map<std::array<uint32_t, 3>, TexObject> ColorViews;
    std::map<std::array<uint32_t, 3>, TexObject> DepthViews;
    std::array<ColorTarget*, 8> ColorTargets{};
    DepthTarget* DepthTargetPtr{nullptr};
    std::array<ColorImageKey, 8> ColorTargetKeys{};
    ColorImageKey DepthTargetKey{};

    std::array<uint32_t, LatteRegisterCount> Regs{};
    uint64_t RegGeneration{0};
    uint64_t UfRegGeneration{0};
    bool VsFromRegs{false};
    bool PsFromRegs{false};

    std::array<BoundTexture, 96> BoundTextures{};
    std::array<std::array<TexObject*, 5>, 96> Units{};
    std::array<SamplerSlotState, 54> Samplers{};
    std::array<bool, 54> SamplerCompare{};
    float SamplerMaxAnisotropy{1.0f};
    std::array<AttribBufferState, 32> Attrib{};
    std::array<std::array<uint32_t, 1024>, 2> UniformWords{};
    std::array<std::array<UniformBlockState, 16>, 2> UniformBlocks{};
    std::array<::SplatPortEngine::Renderer::Vulkan::UploadSpan, 48> UboBindingPoints{};
    std::array<uint64_t, 2> UniformGeneration{};

    std::unordered_map<uint32_t, FetchShaderInfo> FetchShaders;
    uint32_t ActiveFetch{0};
    const FetchShaderInfo* CachedFetchPtr{nullptr};
    uint32_t CachedFetchAddr{0};
    uint32_t CurVs{0};
    uint32_t CurPs{0};
    uint32_t CurVsAttribs{0};
    uint64_t ShaderGeneration{0};
    std::unordered_map<uint32_t, NativeContextSnapshot> ContextSnapshots;

    RasterState Raster{};
    FramebufferState Framebuffer{};
    uint32_t CurrentFboId{0};
    bool HasPendingTargetClears{false};
    bool ColorWrite{true};
    uint32_t TargetMasks{0xFFFFFFFFu};
    bool ConditionalDraw{true};
    uint32_t DrawInstances{1};
    uint32_t DrawFirstInstance{0};
    uint32_t InstanceUniform{0};
    bool SingleInstanceFetch{false};

    std::array<uint32_t, 2> ScanFormats{};
    std::array<::SplatPortEngine::Renderer::Vulkan::Image*, 2> ScanImage{};
    std::array<uint32_t, 2> ScanW{};
    std::array<uint32_t, 2> ScanH{};
    uint32_t ScanTvSourceId{0};
    uint32_t ScanDrcSourceId{0};

    const FetchShaderInfo* FindFetchInfo(uint32_t FsAddr) const {
        if (FsAddr == 0) return nullptr;
        if (CachedFetchPtr && CachedFetchAddr == FsAddr) return CachedFetchPtr;
        const auto It = FetchShaders.find(FsAddr);
        if (It == FetchShaders.end()) return nullptr;
        const_cast<RenderState*>(this)->CachedFetchAddr = FsAddr;
        const_cast<RenderState*>(this)->CachedFetchPtr = &It->second;
        return &It->second;
    }

    void InvalidateFetchCache() {
        CachedFetchPtr = nullptr;
        CachedFetchAddr = 0;
    }
};

} // namespace SplatPortEngine::Renderer::Backends::Gx2
