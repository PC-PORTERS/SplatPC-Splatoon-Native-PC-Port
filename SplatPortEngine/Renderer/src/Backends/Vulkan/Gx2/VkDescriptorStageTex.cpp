#include "Gx2/RenderApi.hpp"
#include "Gx2/WriteWatch.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/Gx2/VkStageDescriptorCache.hpp"
#include "Backends/Vulkan/VkDebugDiag.hpp"
#include "Backends/Vulkan/VkSync.hpp"

#include <bit>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

void ResetStageTextureCache() {}

static inline VkImageView FastTextureObjectView(TexObject& Tex, uint32_t Dim, bool IntegerSampler) {
    if (!Tex.ImagePtr) return VK_NULL_HANDLE;
    const uint8_t Flags = static_cast<uint8_t>((Dim & 7u) | (IntegerSampler ? 8u : 0u) | (Tex.Integer ? 32u : 0u) |
                                               (Tex.Depth ? 64u : 0u));
    const uint64_t ImgSerial = Tex.ImagePtr->ImageSerial;
    if (Tex.CachedView && ImgSerial && Tex.CachedImageSerial == ImgSerial && Tex.CachedViewFlags == Flags &&
        Tex.CachedGx2Format == Tex.Gx2Format && Tex.CachedViewFormat == Tex.ViewFormat &&
        Tex.CachedSwizzle == Tex.Swizzle && Tex.CachedBaseLevel == Tex.Params.BaseLevel &&
        Tex.CachedMaxLevel == Tex.Params.MaxLevel && Tex.CachedLevels == Tex.Levels && Tex.CachedLayers == Tex.Layers) {
        return Tex.CachedView;
    }
    return TextureObjectView(Tex, Dim, IntegerSampler, false);
}

void BuildStageTextures(uint8_t* Mem, RenderState& S, Program& Prog, unsigned Stage, StageDescriptors& D,
                        uint64_t& OutTexBuildId, uint64_t& OutTexWriteHash) {
    const auto& Info = Prog.Info[Stage];
    const auto& Vk = Info.Vk;
    const uint64_t EffColorRev = S.EffectiveColorRevision();
    const uint64_t EffDepthRev = S.EffectiveDepthRevision();
    const uint64_t ImgWriteGen = ::SplatPortEngine::Renderer::Vulkan::GetImageWriteGeneration();
    auto& Cache = Prog.StageTexCache[Stage];
    if (Cache.Valid && Cache.TexGen == S.TextureGen[Stage] && Cache.SamplerGen == S.SamplerGen[Stage] &&
        Cache.TexInvGen == S.TexInvalidationGen && Cache.ColorRev == EffColorRev && Cache.DepthRev == EffDepthRev &&
        Cache.ImgWriteGen == ImgWriteGen && !S.HasPendingTargetClears) {
        for (uint32_t I = 0u; I < Cache.Count; ++I) {
            const auto& Img = Cache.Images[I];
            AppendStageImageWrite(D, Img.Sampler, Img.View, Img.Binding);
            if (Img.ReadImage && D.ReadImageCount < D.ReadImages.size()) {
                D.ReadImages[D.ReadImageCount] = Img.ReadImage;
                D.ReadStages[D.ReadImageCount++] = Img.ReadStage;
            }
        }
        OutTexBuildId = Cache.TexBuildId;
        OutTexWriteHash = Cache.TexWriteHash;
        return;
    }

    uint64_t ReadHash = 0x517CC1B727220A95ull ^ uint64_t(Stage);
    uint64_t WriteHash = 0x9E3779B97F4A7C15ull ^ (uint64_t(Stage) << 32) ^ Prog.LiveTextures[Stage];
    bool AllPlainAndOk = !S.HasPendingTargetClears;
    uint32_t CachedCount = 0u;

    for (uint32_t M = Prog.LiveTextures[Stage]; M != 0u; M &= M - 1u) {
        const unsigned T = static_cast<unsigned>(std::countr_zero(M));
        const uint32_t Unit = (Stage == 0 ? 32u : 0u) + T;
        const uint32_t SIdx = (Stage == 0 ? 18u : 0u) + T;
        if (S.SamplerCompare[SIdx] != Info.TextureCompare[T]) SetSamplerComparison(Unit, Info.TextureCompare[T]);
        const auto* Ent = S.TextureEntries[Unit];
        const bool GuestDirty =
            Ent && Ent->GuestWriteTracked && (Ent->GuestWriteSeq != Renderer::Gx2::GuestWriteSequence());
        if (!Ent || Ent->Verify || Ent->InvalidateGen != S.TexInvalidationGen || GuestDirty || !Ent->NoColorAlias ||
            !Ent->NoDepthAlias || Ent->ColorRevision != EffColorRev || Ent->DepthRevision != EffDepthRev) {
            RefreshBoundRenderTexture(Unit, Mem);
            Ent = S.TextureEntries[Unit];
        }

        const uint32_t Dim = Vk.TextureDim[T];
        const bool Integer = Vk.TextureInteger[T], Shadow = Vk.TextureShadow[T];
        const uint32_t TargetIdx = (Dim == 1u) ? 4u : (Dim == 3u) ? 1u : (Dim == 5u) ? 2u : (Dim == 4u) ? 3u : 0u;
        TexObject* Tex = (Dim == 0u) ? nullptr : S.Units[Unit][TargetIdx];
        auto& Samp = S.Samplers[SIdx];

        TexParams Params = Tex ? Tex->Params : TexParams{};
        if (Tex && Samp.Valid) Params = Samp.Params;
        const char* DummyReason = nullptr;
        bool Ok = Tex && Tex->ImagePtr && Tex->ImagePtr->Handle && Tex->CompleteStorage;
        if (!Ok) DummyReason = !Tex ? "no_tex" : (!Tex->ImagePtr || !Tex->ImagePtr->Handle) ? "no_img" : "incomplete";
        if (Ok && Shadow && !Tex->Depth) {
            AllPlainAndOk = false;
            Tex = EnsureShadowDepthCopy(*Tex);
            if (!Tex) {
                Ok = false;
                DummyReason = "shadow_copy";
            }
        }
        if (Ok && Integer != Tex->Integer && (Tex->Compressed || !Integer)) {
            Ok = false;
            DummyReason = "int_mismatch";
        }
        if (!Ok || !Ent || Ent->Verify || !Ent->NoColorAlias || !Ent->NoDepthAlias ||
            Ent->ColorRevision != EffColorRev || Ent->DepthRevision != EffDepthRev) {
            AllPlainAndOk = false;
        }
        if (!Ok) {
            ::SplatPortEngine::Renderer::Vulkan::DebugDiag::NoteDummyTexture(
                Prog.Id, Stage, Unit, Dim, Integer, Shadow, S.BoundTextures[Unit].Address, Tex ? Tex->Gx2Format : 0u,
                (Tex && Tex->ImagePtr) ? Tex->ImagePtr->Desc.Width : 0u,
                (Tex && Tex->ImagePtr) ? Tex->ImagePtr->Desc.Height : 0u, DummyReason);
            Tex = DummyTexture(Dim ? Dim : 2u, Integer, false, Shadow);
            Params = Tex->Params;
        }
        VkImageView View = FastTextureObjectView(*Tex, Dim ? Dim : 2u, Integer);
        if (!View) {
            AllPlainAndOk = false;
            ::SplatPortEngine::Renderer::Vulkan::DebugDiag::NoteDummyTexture(
                Prog.Id, Stage, Unit, Dim, Integer, Shadow, S.BoundTextures[Unit].Address, Tex ? Tex->Gx2Format : 0u,
                (Tex && Tex->ImagePtr) ? Tex->ImagePtr->Desc.Width : 0u,
                (Tex && Tex->ImagePtr) ? Tex->ImagePtr->Desc.Height : 0u, "null_view");
            Tex = DummyTexture(Dim ? Dim : 2u, Integer, false, Shadow);
            Params = Tex->Params;
            View = FastTextureObjectView(*Tex, Dim ? Dim : 2u, Integer);
        }
        const bool IntSamp = Integer || Tex->Integer;
        VkSampler Sampler = VK_NULL_HANDLE;
        if (Ok && Samp.Valid && Samp.CachedSampler && Samp.CachedShadow == Shadow && Samp.CachedInteger == IntSamp) {
            Sampler = Samp.CachedSampler;
        } else {
            Sampler = TextureObjectSampler(Params, Shadow, IntSamp);
            if (Ok && Samp.Valid) {
                Samp.CachedSampler = Sampler;
                Samp.CachedShadow = Shadow;
                Samp.CachedInteger = IntSamp;
            }
        }
        ::SplatPortEngine::Renderer::Vulkan::Image* ReadImg = nullptr;
        VkPipelineStageFlags2 ReadStage = 0u;
        if (Tex && Tex->ImagePtr && Tex->ImagePtr->Handle && D.ReadImageCount < D.ReadImages.size()) {
            ReadStage = (Stage == 0) ? VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT : VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
            ReadImg = Tex->ImagePtr;
            D.ReadImages[D.ReadImageCount] = ReadImg;
            D.ReadStages[D.ReadImageCount++] = ReadStage;
            ReadHash ^=
                reinterpret_cast<uintptr_t>(ReadImg) + 0x9E3779B97F4A7C15ull + (ReadHash << 6) + (ReadHash >> 2);
            ReadHash *= 0xBF58476D1CE4E5B9ull;
        }
        const uint32_t DstBind = uint32_t(Vk.TextureBindings[T]);
        AppendStageImageWrite(D, Sampler, View, DstBind);
        if (AllPlainAndOk && CachedCount < Cache.Images.size()) {
            Cache.Images[CachedCount++] = {Sampler, View, ReadImg, ReadStage, DstBind};
        }
        const uint64_t Item = reinterpret_cast<uintptr_t>(View) ^
                              (reinterpret_cast<uintptr_t>(Sampler) * 0x9E3779B97F4A7C15ull) ^ uint64_t(DstBind);
        WriteHash = (WriteHash ^ Item) * 0x94D049BB133111EBull;
    }

    OutTexBuildId = ReadHash | 1ull;
    OutTexWriteHash = WriteHash | 1ull;
    if (AllPlainAndOk && CachedCount <= Cache.Images.size()) {
        Cache.Valid = true;
        Cache.TexGen = S.TextureGen[Stage];
        Cache.SamplerGen = S.SamplerGen[Stage];
        Cache.TexInvGen = S.TexInvalidationGen;
        Cache.ColorRev = EffColorRev;
        Cache.DepthRev = EffDepthRev;
        Cache.ImgWriteGen = ::SplatPortEngine::Renderer::Vulkan::GetImageWriteGeneration();
        Cache.TexBuildId = OutTexBuildId;
        Cache.TexWriteHash = OutTexWriteHash;
        Cache.Count = CachedCount;
    } else {
        Cache.Valid = false;
    }
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
