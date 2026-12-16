#include "Gx2/RenderApi.hpp"
#include "Backends/Vulkan/Resolution.hpp"
#include "Gx2/Surface.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/VkDebugDiag.hpp"
#include "Backends/Vulkan/VkDevice.hpp"

#include <algorithm>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

void BindTargetFramebuffer() {
    auto& S = State();
    ++S.FramebufferGen;
    ++Counters().FramebufferBinds;
    if (!S.TargetMasks && S.DepthTargetPtr) {
        FramebufferState Fb{};
        Fb.Depth = S.DepthTargetPtr;
        Fb.DepthOnly = true;
        Fb.Valid = true;
        S.Framebuffer = Fb;
        S.CurrentFboId = S.DepthTargetPtr->Id;
        return;
    }
    FramebufferState Fb{};
    ColorTarget* FirstAttached = nullptr;
    for (unsigned I = 0; I < 8; ++I) {
        ColorTarget* Target = S.ColorTargets[I];
        const bool Attached = Target && (S.TargetMasks & (15u << (4u * I))) != 0u;
        Fb.Colors[I] = Attached ? Target : nullptr;
        if (Attached && !FirstAttached) FirstAttached = Target;
    }
    if (!FirstAttached) {
        if (S.DepthTargetPtr) {
            Fb.Depth = S.DepthTargetPtr;
            Fb.DepthOnly = true;
            Fb.Valid = true;
            S.Framebuffer = Fb;
            S.CurrentFboId = S.DepthTargetPtr->Id;
        } else {
            S.Framebuffer = FramebufferState{};
            S.CurrentFboId = 0;
        }
        return;
    }
    Fb.Valid = true;
    const bool DepthMatchesExtent = S.DepthTargetPtr && S.DepthTargetPtr->Width == FirstAttached->Width &&
                                    S.DepthTargetPtr->Height == FirstAttached->Height &&
                                    S.DepthTargetPtr->Img.Desc.Width == FirstAttached->Img.Desc.Width &&
                                    S.DepthTargetPtr->Img.Desc.Height == FirstAttached->Img.Desc.Height;
    if (S.DepthTargetPtr && (S.Raster.DepthTest || S.Raster.StencilTest || DepthMatchesExtent)) {
        Fb.Depth = S.DepthTargetPtr;
    }
    S.Framebuffer = Fb;
    S.CurrentFboId = FirstAttached->Id;
}

std::array<float, 2> FramebufferCoordinateScale() {
    const auto& S = State();
    for (const auto* Color : S.Framebuffer.Colors) {
        if (Color) return Color->Tex.CoordinateScale;
    }
    if (const auto* Depth = S.Framebuffer.Depth) return Depth->Tex.CoordinateScale;
    return {1.0f, 1.0f};
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal

namespace SplatPortEngine::Renderer::Backends::Gx2 {

void SetTargetChannelMasks(uint32_t Masks) {
    auto& S = Internal::State();
    S.Regs[0xA08Eu] = Masks;
    S.TargetMasks = Masks;
    Internal::ApplyChannelMasks();
    Internal::BindTargetFramebuffer();
    ++S.PipelineRegGen;
    ++S.UniformGeneration[0];
    ++S.UniformGeneration[1];
}

void SetColorBuffer(uint32_t CbAddr, uint8_t* Mem, const uint8_t* Descriptor, uint32_t Target) {
    if (!::SplatPortEngine::Renderer::Vulkan::IsDeviceReady() || Target >= 8u) return;
    auto& S = Internal::State();
    if (!CbAddr) {
        if (!S.ColorTargets[Target]) return;
        S.ColorTargets[Target] = nullptr;
        S.ColorTargetKeys[Target] = {};
        Internal::BindTargetFramebuffer();
        return;
    }
    const auto* Data = Descriptor ? Descriptor : (Mem + CbAddr);
    const ColorImageKey Key = Internal::BuildColorImageKey(CbAddr, Mem, Data);
    if (S.ColorTargets[Target] && S.ColorTargetKeys[Target] == Key) return;

    auto It = S.CbMap.find(Key);
    if (It == S.CbMap.end()) {
        uint32_t W = Internal::ReadDescriptorWord(Data, Renderer::Gx2::SurfaceOffset::Width);
        uint32_t H = Internal::ReadDescriptorWord(Data, Renderer::Gx2::SurfaceOffset::Height);
        const uint32_t Fmt = Internal::ReadDescriptorWord(Data, Renderer::Gx2::SurfaceOffset::Format);
        W = std::max(1u, (W ? W : 1920u) >> std::min(Key[5], 31u));
        H = std::max(1u, (H ? H : 1080u) >> std::min(Key[5], 31u));

        ColorTarget Entry{};
        Entry.Width = W;
        Entry.Height = H;
        Entry.Gx2Format = Fmt;
        Entry.Fmt = Internal::GetVkFormat(Fmt);
        Entry.Id = S.NextObjectId++;

        ::SplatPortEngine::Renderer::Vulkan::ImageDesc Desc{};
        Desc.Format = Entry.Fmt.Format;
        const uint32_t Dim = Internal::ReadDescriptorWord(Data, Renderer::Gx2::SurfaceOffset::Dim);
        const VkExtent2D Ext = (Entry.Fmt.Integer || Entry.Fmt.Compressed || (Dim != 1u && Dim != 6u))
                                   ? VkExtent2D{W, H}
                                   : Renderer::Gx2::ScreenTargetExtent(W, H, S.DisplayExtent);
        Desc.Width = Ext.width;
        Desc.Height = Ext.height;
        Desc.Usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        if (!Entry.Fmt.Compressed && !Entry.Fmt.Depth &&
            ::SplatPortEngine::Renderer::Vulkan::FormatSupports(Entry.Fmt.Attachment,
                                                                VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT)) {
            Desc.Usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        }
        if (Entry.Fmt.Srgb || Fmt == 0x01Au || Fmt == 0x019u || Fmt == 0x419u || Fmt == 0x122u || Fmt == 0x322u ||
            Fmt == 0x823u)
            Desc.Flags |= VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT;
        if (!::SplatPortEngine::Renderer::Vulkan::CreateImage(Entry.Img, Desc)) return;
        if (!Entry.Fmt.Compressed && !Entry.Fmt.Depth) {
            Entry.PendingClear = true;
            Entry.PendingClearColor = VkClearColorValue{};
            S.HasPendingTargetClears = true;
        }

        Entry.Tex.Id = Entry.Id;
        Entry.Tex.Target = TexTarget::Texture2D;
        Entry.Tex.Gx2Format = Fmt;
        Entry.Tex.ViewFormat = Entry.Fmt.Format;
        Entry.Tex.Integer = Entry.Fmt.Integer;
        Entry.Tex.Compressed = Entry.Fmt.Compressed;
        Entry.Tex.Params.MinFilter = Entry.Tex.Params.MagFilter =
            Entry.Fmt.Integer ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
        Entry.Tex.Params.MaxLevel = 0;
        Entry.Tex.CoordinateScale = Renderer::Gx2::ImageCoordinateScale(Entry.Img, W, H);
        It = S.CbMap.emplace(Key, std::move(Entry)).first;
        auto& Bucket = S.ColorByImage[Key[0]];
        Bucket.Entries.push_back(&*It);
        Bucket.Revision = ++S.ColorViewRevision;
        ::SplatPortEngine::Renderer::Vulkan::DebugDiag::NoteTargetCreate("CB", Key[0], Fmt, uint32_t(Desc.Format), W, H,
                                                                         Desc.Width, Desc.Height);
        It->second.Tex.ImagePtr = &It->second.Img;
    }

    S.ColorTargets[Target] = &It->second;
    S.ColorTargetKeys[Target] = Key;
    Internal::BindTargetFramebuffer();
    ++S.UniformGeneration[0];
    ++S.UniformGeneration[1];
}

void SetDepthBuffer(uint32_t DbAddr, uint8_t* Mem, const uint8_t* Descriptor) {
    if (!::SplatPortEngine::Renderer::Vulkan::IsDeviceReady()) return;
    auto& S = Internal::State();
    if (!DbAddr) {
        if (!S.DepthTargetPtr) return;
        S.DepthTargetPtr = nullptr;
        S.DepthTargetKey = {};
        Internal::BindTargetFramebuffer();
        return;
    }
    const auto* Data = Descriptor ? Descriptor : (Mem + DbAddr);
    const ColorImageKey Key = Internal::BuildColorImageKey(DbAddr, Mem, Data);
    if (S.DepthTargetPtr && S.DepthTargetKey == Key) return;

    auto [It, Inserted] = S.DepthMap.try_emplace(Key);
    if (Inserted) {
        ++S.DepthViewRevision;
        auto& Entry = It->second;
        const uint32_t Mip = Key[5];
        Entry.Width = std::max(1u, Key[2] >> std::min(Mip, 31u));
        Entry.Height = std::max(1u, Key[3] >> std::min(Mip, 31u));
        const bool FloatStencil = Key[1] == 0x81Cu;
        const auto& Caps = ::SplatPortEngine::Renderer::Vulkan::GetCaps();
        Entry.Stencil = ((Key[1] & 63u) == 0x11u) || FloatStencil;
        Entry.Gx2Format = Key[1];
        Entry.Format = FloatStencil         ? VK_FORMAT_D32_SFLOAT_S8_UINT
                       : Entry.Stencil      ? (Caps.D24S8 ? VK_FORMAT_D24_UNORM_S8_UINT : VK_FORMAT_D32_SFLOAT_S8_UINT)
                       : (Key[1] == 0x80Eu) ? VK_FORMAT_D32_SFLOAT
                                            : VK_FORMAT_D16_UNORM;
        Entry.Id = S.NextObjectId++;

        ::SplatPortEngine::Renderer::Vulkan::ImageDesc Desc{};
        Desc.Format = Entry.Format;
        const uint32_t Dim = Internal::ReadDescriptorWord(Data, Renderer::Gx2::SurfaceOffset::Dim);
        const VkExtent2D Ext = (Dim == 1u || Dim == 6u)
                                   ? Renderer::Gx2::ScreenTargetExtent(Entry.Width, Entry.Height, S.DisplayExtent)
                                   : VkExtent2D{Entry.Width, Entry.Height};
        Desc.Width = Ext.width;
        Desc.Height = Ext.height;
        Desc.Usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
                     VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        if (!::SplatPortEngine::Renderer::Vulkan::CreateImage(Entry.Img, Desc)) {
            S.DepthMap.erase(It);
            ++S.DepthViewRevision;
            return;
        }
        auto& Bucket = S.DepthByImage[Key[0]];
        Bucket.Entries.push_back(&*It);
        Bucket.Revision = ++S.DepthViewRevision;
        Entry.PendingDepthClear = true;
        Entry.PendingStencilClear = Entry.Stencil;
        Entry.PendingClearDepth = 0.0f;
        Entry.PendingClearStencil = 0u;
        S.HasPendingTargetClears = true;
        ::SplatPortEngine::Renderer::Vulkan::DebugDiag::NoteTargetCreate(
            "DB", Key[0], Key[1], uint32_t(Desc.Format), Entry.Width, Entry.Height, Desc.Width, Desc.Height);
        Entry.Tex.ImagePtr = &Entry.Img;
        Entry.Tex.Target = TexTarget::Texture2D;
        Entry.Tex.Gx2Format = Key[1];
        Entry.Tex.ViewFormat = Entry.Format;
        Entry.Tex.Depth = true;
        Entry.Tex.Params.MinFilter = Entry.Tex.Params.MagFilter = VK_FILTER_NEAREST;
        Entry.Tex.Params.MaxLevel = 0;
        Entry.Tex.Id = Entry.Id;
        Entry.Tex.CoordinateScale = Renderer::Gx2::ImageCoordinateScale(Entry.Img, Entry.Width, Entry.Height);

        FramebufferState Fb{};
        Fb.Depth = &Entry;
        Fb.DepthOnly = true;
        Fb.Valid = true;
        S.Framebuffer = Fb;
        S.CurrentFboId = Entry.Id;
    }

    S.DepthTargetPtr = &It->second;
    S.DepthTargetKey = Key;
    Internal::BindTargetFramebuffer();
    Internal::CaptureColorAsDepthKey(Key);
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2
