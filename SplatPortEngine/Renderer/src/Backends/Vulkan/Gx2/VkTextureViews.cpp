#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/Gx2/VkTextureViewFormat.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkImages.hpp"
#include "Backends/Vulkan/VkMemory.hpp"
#include "Backends/Vulkan/VkSync.hpp"

#include <algorithm>
#include <array>
#include <map>
#include <vector>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

void ResetSamplerMruCache();

namespace TexViewDetail {

struct DummyEntry {
    ::SplatPortEngine::Renderer::Vulkan::Image Img{};
    TexObject Tex{};
    bool Ready{false};
};

struct ShadowCopyEntry {
    ::SplatPortEngine::Renderer::Vulkan::Image Img{};
    ::SplatPortEngine::Renderer::Vulkan::Buffer Staging{};
    TexObject Tex{};
    uint64_t SourceGeneration{~0ull};
};

std::map<std::array<uint32_t, 4>, DummyEntry> Dummies;
std::map<uint32_t, ShadowCopyEntry> ShadowCopies;

static VkComponentSwizzle SwizzleComponent(uint32_t Sel) {
    constexpr VkComponentSwizzle Map[6] = {VK_COMPONENT_SWIZZLE_R, VK_COMPONENT_SWIZZLE_G,    VK_COMPONENT_SWIZZLE_B,
                                           VK_COMPONENT_SWIZZLE_A, VK_COMPONENT_SWIZZLE_ZERO, VK_COMPONENT_SWIZZLE_ONE};
    return Sel < 6u ? Map[Sel] : VK_COMPONENT_SWIZZLE_ZERO;
}

static VkFormat IntegerViewFormat(VkFormat F, bool Sint) {
    switch (F) {
    case VK_FORMAT_R8_UNORM: return Sint ? VK_FORMAT_R8_SINT : VK_FORMAT_R8_UINT;
    case VK_FORMAT_R8G8_UNORM: return Sint ? VK_FORMAT_R8G8_SINT : VK_FORMAT_R8G8_UINT;
    case VK_FORMAT_R8G8B8A8_UNORM:
    case VK_FORMAT_R8G8B8A8_SRGB: return Sint ? VK_FORMAT_R8G8B8A8_SINT : VK_FORMAT_R8G8B8A8_UINT;
    case VK_FORMAT_R16_UNORM:
    case VK_FORMAT_R16_SNORM:
    case VK_FORMAT_R16_SFLOAT: return Sint ? VK_FORMAT_R16_SINT : VK_FORMAT_R16_UINT;
    case VK_FORMAT_R16G16_UNORM:
    case VK_FORMAT_R16G16_SNORM:
    case VK_FORMAT_R16G16_SFLOAT: return Sint ? VK_FORMAT_R16G16_SINT : VK_FORMAT_R16G16_UINT;
    case VK_FORMAT_R16G16B16A16_UNORM:
    case VK_FORMAT_R16G16B16A16_SNORM:
    case VK_FORMAT_R16G16B16A16_SFLOAT: return Sint ? VK_FORMAT_R16G16B16A16_SINT : VK_FORMAT_R16G16B16A16_UINT;
    case VK_FORMAT_R32_SFLOAT: return Sint ? VK_FORMAT_R32_SINT : VK_FORMAT_R32_UINT;
    case VK_FORMAT_R32G32_SFLOAT: return Sint ? VK_FORMAT_R32G32_SINT : VK_FORMAT_R32G32_UINT;
    case VK_FORMAT_R32G32B32A32_SFLOAT:
    case VK_FORMAT_R32G32B32A32_UINT:
    case VK_FORMAT_R32G32B32A32_SINT: return Sint ? VK_FORMAT_R32G32B32A32_SINT : VK_FORMAT_R32G32B32A32_UINT;
    case VK_FORMAT_A2B10G10R10_UNORM_PACK32: return VK_FORMAT_A2B10G10R10_UINT_PACK32;
    default: return VK_FORMAT_UNDEFINED;
    }
}

} // namespace TexViewDetail

TexObject* DummyTexture(uint32_t Dim, bool Integer, bool Sint, bool Shadow) {
    auto& D = TexViewDetail::Dummies[{Dim, uint32_t(Integer), uint32_t(Sint), uint32_t(Shadow)}];
    if (!D.Ready) {
        ::SplatPortEngine::Renderer::Vulkan::ImageDesc Desc{};
        Desc.Type = (Dim == 1u) ? VK_IMAGE_TYPE_1D : (Dim == 5u) ? VK_IMAGE_TYPE_3D : VK_IMAGE_TYPE_2D;
        Desc.Format = Shadow    ? VK_FORMAT_D32_SFLOAT
                      : Integer ? (Sint ? VK_FORMAT_R32G32B32A32_SINT : VK_FORMAT_R32G32B32A32_UINT)
                                : VK_FORMAT_R8G8B8A8_UNORM;
        Desc.Width = Desc.Height = 1;
        Desc.Layers = (Dim == 4u) ? 6u : 1u;
        Desc.Usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        if (Dim == 4u) Desc.Flags |= VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;
        if (::SplatPortEngine::Renderer::Vulkan::CreateImage(D.Img, Desc)) {
            if (Shadow)
                ClearImageDepth(D.Img, 0.0f, 0);
            else {
                VkClearColorValue Clear{};
                if (Integer)
                    Clear.uint32[3] = 1u;
                else
                    Clear.float32[3] = 1.0f;
                ClearImageColor(D.Img, Clear);
            }
            D.Tex.Id = State().NextObjectId++;
            D.Tex.ImagePtr = &D.Img;
            D.Tex.Target = (Dim == 1u)   ? TexTarget::Texture1D
                           : (Dim == 3u) ? TexTarget::Texture2DArray
                           : (Dim == 4u) ? TexTarget::TextureCubeArray
                           : (Dim == 5u) ? TexTarget::Texture3D
                                         : TexTarget::Texture2D;
            D.Tex.ViewFormat = Desc.Format;
            D.Tex.Layers = Desc.Layers;
            D.Tex.Integer = Integer;
            D.Tex.Depth = Shadow;
            D.Tex.Params.MinFilter = D.Tex.Params.MagFilter = VK_FILTER_NEAREST;
            D.Tex.Params.CompareEnable = Shadow;
            D.Tex.Params.CompareOp = VK_COMPARE_OP_ALWAYS;
            D.Ready = true;
        }
    }
    return D.Ready ? &D.Tex : nullptr;
}

TexObject* EnsureShadowDepthCopy(TexObject& Source) {
    if (!Source.ImagePtr || !Source.ImagePtr->Handle) return nullptr;
    const auto& Src = *Source.ImagePtr;
    const VkFormat DstFmt = (Src.Desc.Format == VK_FORMAT_R32_SFLOAT)  ? VK_FORMAT_D32_SFLOAT
                            : (Src.Desc.Format == VK_FORMAT_R16_UNORM) ? VK_FORMAT_D16_UNORM
                                                                       : VK_FORMAT_UNDEFINED;
    if (DstFmt == VK_FORMAT_UNDEFINED) return nullptr;
    const uint32_t Bpp = (DstFmt == VK_FORMAT_D32_SFLOAT) ? 4u : 2u;

    auto& Entry = TexViewDetail::ShadowCopies[Source.Id];
    if (!Entry.Img.Handle || Entry.Img.Desc.Width != Src.Desc.Width || Entry.Img.Desc.Height != Src.Desc.Height ||
        Entry.Img.Desc.Layers != Src.Desc.Layers || Entry.Img.Desc.Levels != Src.Desc.Levels ||
        Entry.Img.Desc.Type != Src.Desc.Type || Entry.Img.Desc.Format != DstFmt) {
        ::SplatPortEngine::Renderer::Vulkan::DestroyImage(Entry.Img);
        ::SplatPortEngine::Renderer::Vulkan::DestroyBuffer(Entry.Staging);
        ::SplatPortEngine::Renderer::Vulkan::ImageDesc Desc = Src.Desc;
        Desc.Format = DstFmt;
        Desc.Flags &= ~VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT;
        Desc.Usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        if (!::SplatPortEngine::Renderer::Vulkan::CreateImage(Entry.Img, Desc)) return nullptr;
        VkDeviceSize TotalBytes = 0;
        for (uint32_t L = 0; L < Src.Desc.Levels; ++L)
            TotalBytes += VkDeviceSize(std::max(1u, Src.Desc.Width >> L)) * std::max(1u, Src.Desc.Height >> L) *
                          Src.Desc.Layers * Bpp;
        Entry.Staging = ::SplatPortEngine::Renderer::Vulkan::CreateBuffer(
            TotalBytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
            ::SplatPortEngine::Renderer::Vulkan::MemoryUse::DeviceLocal);
        if (!Entry.Staging.Handle) {
            ::SplatPortEngine::Renderer::Vulkan::DestroyImage(Entry.Img);
            return nullptr;
        }
        Entry.SourceGeneration = ~0ull;
        if (!Entry.Tex.Id) Entry.Tex.Id = State().NextObjectId++;
    }

    const uint32_t Id = Entry.Tex.Id;
    Entry.Tex = Source;
    Entry.Tex.Id = Id;
    Entry.Tex.ImagePtr = &Entry.Img;
    Entry.Tex.CachedView = VK_NULL_HANDLE;
    Entry.Tex.CachedImageSerial = 0;
    Entry.Tex.ViewFormat = DstFmt;
    Entry.Tex.Depth = true;
    Entry.Tex.Integer = Entry.Tex.Compressed = false;
    if (Entry.SourceGeneration != Src.ContentGeneration) {
        EndRendering();
        VkCommandBuffer Cb = ::SplatPortEngine::Renderer::Vulkan::GetCommandBuffer();
        ::SplatPortEngine::Renderer::Vulkan::BarrierIfDirty();
        std::vector<VkBufferImageCopy> Regions;
        VkDeviceSize Off = 0;
        for (uint32_t L = 0; L < Src.Desc.Levels; ++L) {
            const uint32_t W = std::max(1u, Src.Desc.Width >> L), H = std::max(1u, Src.Desc.Height >> L);
            VkBufferImageCopy R{};
            R.bufferOffset = Off;
            R.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, L, 0, Src.Desc.Layers};
            R.imageExtent = {W, H, 1};
            Regions.push_back(R);
            Off += VkDeviceSize(W) * H * Src.Desc.Layers * Bpp;
        }
        vkCmdCopyImageToBuffer(Cb, Src.Handle, VK_IMAGE_LAYOUT_GENERAL, Entry.Staging.Handle, uint32_t(Regions.size()),
                               Regions.data());
        VkMemoryBarrier Barrier{};
        Barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
        Barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        Barrier.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
        vkCmdPipelineBarrier(Cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &Barrier, 0,
                             nullptr, 0, nullptr);
        for (auto& R : Regions) R.imageSubresource.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
        vkCmdCopyBufferToImage(Cb, Entry.Staging.Handle, Entry.Img.Handle, VK_IMAGE_LAYOUT_GENERAL,
                               uint32_t(Regions.size()), Regions.data());
        ::SplatPortEngine::Renderer::Vulkan::NoteImageGpuWrite(Entry.Img);
        Entry.SourceGeneration = Src.ContentGeneration;
    }
    return &Entry.Tex;
}

VkImageView TextureObjectView(TexObject& Tex, uint32_t Dim, bool IntegerSampler, bool SintSampler) {
    if (!Tex.ImagePtr) return VK_NULL_HANDLE;
    const uint8_t Flags = static_cast<uint8_t>((Dim & 7u) | (IntegerSampler ? 8u : 0u) | (SintSampler ? 16u : 0u) |
                                               (Tex.Integer ? 32u : 0u) | (Tex.Depth ? 64u : 0u));
    const uint64_t ImgSerial = Tex.ImagePtr->ImageSerial;
    if (Tex.CachedView && ImgSerial && Tex.CachedImageSerial == ImgSerial && Tex.CachedViewFlags == Flags &&
        Tex.CachedGx2Format == Tex.Gx2Format && Tex.CachedViewFormat == Tex.ViewFormat &&
        Tex.CachedSwizzle == Tex.Swizzle && Tex.CachedBaseLevel == Tex.Params.BaseLevel &&
        Tex.CachedMaxLevel == Tex.Params.MaxLevel && Tex.CachedLevels == Tex.Levels && Tex.CachedLayers == Tex.Layers) {
        return Tex.CachedView;
    }
    ::SplatPortEngine::Renderer::Vulkan::ImageViewDesc V{};
    V.Type = (Dim == 1u)   ? VK_IMAGE_VIEW_TYPE_1D
             : (Dim == 3u) ? VK_IMAGE_VIEW_TYPE_2D_ARRAY
             : (Dim == 4u) ? VK_IMAGE_VIEW_TYPE_CUBE_ARRAY
             : (Dim == 5u) ? VK_IMAGE_VIEW_TYPE_3D
                           : VK_IMAGE_VIEW_TYPE_2D;
    V.Format = (IntegerSampler && !Tex.Integer) ? TexViewDetail::IntegerViewFormat(Tex.ViewFormat, SintSampler)
                                                : Tex.ViewFormat;
    if (IntegerSampler && Tex.Integer) {
        if (SintSampler && V.Format == VK_FORMAT_R32G32B32A32_UINT) V.Format = VK_FORMAT_R32G32B32A32_SINT;
        if (!SintSampler && V.Format == VK_FORMAT_R32G32B32A32_SINT) V.Format = VK_FORMAT_R32G32B32A32_UINT;
    }
    if (V.Format == VK_FORMAT_UNDEFINED) V.Format = Tex.ImagePtr->Desc.Format;
    if (V.Format == VK_FORMAT_UNDEFINED) return VK_NULL_HANDLE;
    V.Aspect = Tex.Depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
    const uint32_t Base = std::min(Tex.Params.BaseLevel, Tex.Levels ? Tex.Levels - 1u : 0u);
    const uint32_t Last = std::min(Tex.Levels ? Tex.Levels - 1u : 0u, Tex.Params.MaxLevel);
    V.BaseLevel = Base;
    V.Levels = (Last >= Base) ? (Last - Base + 1u) : 1u;
    V.Layers = (V.Type == VK_IMAGE_VIEW_TYPE_2D || V.Type == VK_IMAGE_VIEW_TYPE_1D || V.Type == VK_IMAGE_VIEW_TYPE_3D)
                   ? 1u
                   : std::max(1u, Tex.Layers);
    V.Swizzle = {TexViewDetail::SwizzleComponent(AdjustTextureCompSel(Tex.Gx2Format, (Tex.Swizzle >> 16) & 7u)),
                 TexViewDetail::SwizzleComponent(AdjustTextureCompSel(Tex.Gx2Format, (Tex.Swizzle >> 19) & 7u)),
                 TexViewDetail::SwizzleComponent(AdjustTextureCompSel(Tex.Gx2Format, (Tex.Swizzle >> 22) & 7u)),
                 TexViewDetail::SwizzleComponent(AdjustTextureCompSel(Tex.Gx2Format, (Tex.Swizzle >> 25) & 7u))};
    const VkImageView View = ::SplatPortEngine::Renderer::Vulkan::GetImageView(*Tex.ImagePtr, V);
    Tex.CachedView = View;
    Tex.CachedImageSerial = ImgSerial;
    Tex.CachedGx2Format = Tex.Gx2Format;
    Tex.CachedViewFormat = Tex.ViewFormat;
    Tex.CachedSwizzle = Tex.Swizzle;
    Tex.CachedBaseLevel = Tex.Params.BaseLevel;
    Tex.CachedMaxLevel = Tex.Params.MaxLevel;
    Tex.CachedLevels = Tex.Levels;
    Tex.CachedLayers = Tex.Layers;
    Tex.CachedViewFlags = Flags;
    return View;
}

void ShutdownTexViewsAndSamplers() {
    for (auto& [Key, D] : TexViewDetail::Dummies) ::SplatPortEngine::Renderer::Vulkan::DestroyImage(D.Img);
    TexViewDetail::Dummies.clear();
    for (auto& [Id, C] : TexViewDetail::ShadowCopies) {
        ::SplatPortEngine::Renderer::Vulkan::DestroyImage(C.Img);
        ::SplatPortEngine::Renderer::Vulkan::DestroyBuffer(C.Staging);
    }
    TexViewDetail::ShadowCopies.clear();
    ResetSamplerMruCache();
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
