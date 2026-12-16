#pragma once

#include "Gx2/Pm4State.hpp"
#include "Gx2/R700Types.hpp"
#include "Gx2/ShaderProgram.hpp"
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

struct BoundAliasMemo {
    uint32_t Image{0};
    uint64_t ColorRev{UINT64_MAX};
    uint64_t DepthRev{UINT64_MAX};
    uint64_t ImgGen{0};
    bool IsPlain{false};
};

struct ColorAddrBucket {
    uint64_t Revision{0};
    std::vector<const std::map<ColorImageKey, ColorTarget>::value_type*> Entries;
};

struct DepthAddrBucket {
    uint64_t Revision{0};
    std::vector<const std::map<ColorImageKey, DepthTarget>::value_type*> Entries;
};

struct RenderState {
    uint64_t NextFetchRevision{1};
    VkExtent2D DisplayExtent{1280, 720};
    std::map<ColorImageKey, ColorTarget> CbMap;
    std::map<ColorImageKey, DepthTarget> DepthMap;
    std::unordered_map<uint32_t, ColorAddrBucket> ColorByImage;
    std::unordered_map<uint32_t, DepthAddrBucket> DepthByImage;
    std::map<TextureKey, TextureEntry> TexMap;

    uint64_t ColorViewRevision{0};
    uint64_t DepthViewRevision{0};
    uint64_t EffectiveColorRevision() const noexcept { return ColorViewRevision + CbMap.size(); }
    uint64_t EffectiveDepthRevision() const noexcept { return DepthViewRevision + DepthMap.size(); }

    const ColorAddrBucket* FindColorBucket(uint32_t ImageAddr) const noexcept {
        const auto It = ColorByImage.find(ImageAddr);
        return (It != ColorByImage.end() && !It->second.Entries.empty()) ? &It->second : nullptr;
    }
    const DepthAddrBucket* FindDepthBucket(uint32_t ImageAddr) const noexcept {
        const auto It = DepthByImage.find(ImageAddr);
        return (It != DepthByImage.end() && !It->second.Entries.empty()) ? &It->second : nullptr;
    }

    std::array<TextureEntry*, 96> TextureEntries{};
    std::array<TextureEntryCache, 2048> TextureEntryMru{};
    std::unordered_map<TextureEntryIndexKey, TextureEntry*, TextureEntryIndexHash> TextureEntryIndex;
    std::array<BoundAliasMemo, 96> BoundAliasMemoEntries{};

    uint32_t NextObjectId{1};
    std::map<std::array<uint32_t, 3>, TexObject> ColorViews;
    std::map<std::array<uint32_t, 3>, TexObject> DepthViews;
    std::array<ColorTarget*, 8> ColorTargets{};
    DepthTarget* DepthTargetPtr{nullptr};
    std::array<ColorImageKey, 8> ColorTargetKeys{};
    ColorImageKey DepthTargetKey{};

    std::array<uint32_t, Renderer::Gx2::LatteRegisterCount> Regs{};
    uint64_t RegGeneration{0};
    uint64_t PipelineRegGen{0};
    uint64_t FramebufferGen{0};
    uint64_t UfRegGeneration{0};
    uint64_t VsImportRegGen{0};
    uint64_t TranslatorRegGen{0};
    uint64_t TranslatorTexGen{0};
    uint64_t AttribGen{1};
    uint64_t VertexInvalidationGen{0};
    uint64_t UboInvalidationGen{0};
    uint64_t TexInvalidationGen{0};
    uint64_t ShaderInvalidationGen{0};
    uint64_t StreamoutGen{0};
    std::array<uint64_t, 2> TextureGen{1, 1};
    std::array<uint64_t, 2> SamplerGen{1, 1};
    bool VsFromRegs{false};
    bool PsFromRegs{false};

    std::array<BoundTexture, 96> BoundTextures{};
    std::array<std::array<TexObject*, 5>, 96> Units{};
    std::array<std::array<uint32_t, 5>, 96> UnitSwizzles{};
    std::array<std::array<VkImage, 5>, 96> UnitImages{};
    std::array<SamplerSlotState, 54> Samplers{};
    std::array<bool, 54> SamplerCompare{};
    float SamplerMaxAnisotropy{1.0f};
    std::array<AttribBufferState, 32> Attrib{};
    std::array<std::array<uint32_t, 1024>, 2> UniformWords{};
    std::array<std::array<UniformBlockState, 16>, 2> UniformBlocks{};
    std::array<::SplatPortEngine::Renderer::Vulkan::UploadSpan, 48> UboBindingPoints{};
    std::array<uint64_t, 2> UniformGeneration{};
    std::array<uint64_t, 2> UniformRegGen{};

    std::unordered_map<uint32_t, FetchShaderInfo> FetchShaders;
    uint32_t ActiveFetch{0};
    struct FetchMruSlot {
        uint32_t Addr{0};
        const FetchShaderInfo* Info{nullptr};
    };
    std::array<FetchMruSlot, 64> FetchMru{};
    uint32_t LastFetchAddr{0};
    const FetchShaderInfo* LastFetchPtr{nullptr};
    uint32_t CurVs{0};
    uint32_t CurPs{0};
    Renderer::Gx2::ShaderProgramInfo CurVsInfo{};
    Renderer::Gx2::ShaderProgramInfo CurPsInfo{};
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
        if (LastFetchAddr == FsAddr && LastFetchPtr) return LastFetchPtr;
        auto* Self = const_cast<RenderState*>(this);
        auto& Slot = Self->FetchMru[(FsAddr >> 3) & (FetchMru.size() - 1u)];
        if (Slot.Addr == FsAddr && Slot.Info) {
            Self->LastFetchAddr = FsAddr;
            Self->LastFetchPtr = Slot.Info;
            return Slot.Info;
        }
        const auto It = FetchShaders.find(FsAddr);
        if (It == FetchShaders.end()) return nullptr;
        Slot = {FsAddr, &It->second};
        Self->LastFetchAddr = FsAddr;
        Self->LastFetchPtr = &It->second;
        return &It->second;
    }

    void InvalidateFetchCache() {
        LastFetchAddr = 0u;
        LastFetchPtr = nullptr;
        FetchMru.fill({});
    }
};

} // namespace SplatPortEngine::Renderer::Backends::Gx2
