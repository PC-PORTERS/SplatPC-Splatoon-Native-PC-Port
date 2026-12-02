#include "Gx2/RenderApi.hpp"
#include "Gx2/Detile.hpp"
#include "Gx2/FrameInterp.hpp"
#include "Gx2/Perf.hpp"
#include "Backends/Vulkan/Resolution.hpp"
#include "Gx2/Surface.hpp"
#include "Gx2/SurfaceLayout.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/Gx2/VkTextureViewFormat.hpp"
#include "Backends/Vulkan/VkDebugDiag.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkSync.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <optional>
#include <vector>

namespace SplatPortEngine::Renderer::Backends::Gx2 {

static void UnormBitWidths(VkFormat Format, uint32_t Bits[4]) {
    auto Set = [&](uint32_t R, uint32_t G, uint32_t B, uint32_t A) {
        Bits[0] = R;
        Bits[1] = G;
        Bits[2] = B;
        Bits[3] = A;
    };
    Set(0, 0, 0, 0);
    switch (Format) {
    case VK_FORMAT_R8_UNORM: Set(8, 0, 0, 0); break;
    case VK_FORMAT_R8G8_UNORM: Set(8, 8, 0, 0); break;
    case VK_FORMAT_R8G8B8A8_UNORM:
    case VK_FORMAT_B8G8R8A8_UNORM: Set(8, 8, 8, 8); break;
    case VK_FORMAT_R16_UNORM: Set(16, 0, 0, 0); break;
    case VK_FORMAT_R16G16_UNORM: Set(16, 16, 0, 0); break;
    case VK_FORMAT_R16G16B16A16_UNORM: Set(16, 16, 16, 16); break;
    case VK_FORMAT_A2B10G10R10_UNORM_PACK32: Set(10, 10, 10, 2); break;
    case VK_FORMAT_R5G6B5_UNORM_PACK16: Set(5, 6, 5, 0); break;
    default: break;
    }
}

static float QuantizeUnorm(float Value, uint32_t Bits) {
    if (!Bits || !(Value == Value)) return Value;
    const double MaxVal = double((1ull << Bits) - 1u);
    return float(std::floor(std::clamp(double(Value), 0.0, 1.0) * MaxVal + 0.5) / MaxVal);
}

static void ClearBound(bool Color, bool Depth, bool Stencil) {
    auto& S = Internal::State();
    ::SplatPortEngine::Renderer::Vulkan::DebugDiag::NoteClear(
        Color ? (Depth ? "ClearBuf" : "ClearCol") : "ClearDS", S.CurrentFboId, S.Framebuffer.Valid, S.TargetMasks,
        S.Framebuffer.Depth != nullptr, S.Raster.ClearColor[0], S.Raster.ClearColor[1], S.Raster.ClearColor[2],
        S.Raster.ClearColor[3], S.Raster.ClearDepth, S.DisplayExtent.width, S.DisplayExtent.height);
    if (!S.Framebuffer.Valid || !Internal::EnsureRendering()) return;
    const VkRect2D Area = Internal::GetRenderArea();
    VkClearRect Rect{};
    Rect.layerCount = 1;
    Rect.rect = Area;
    if (S.Raster.ScissorTest) {
        Rect.rect = ResolutionScissor(S.Raster.Scissor.data(), Area.extent, Internal::FramebufferCoordinateScale());
        if (!Rect.rect.extent.width || !Rect.rect.extent.height) return;
    }

    std::vector<VkClearAttachment> Clears;
    if (Color) {
        for (unsigned I = 0; I < 8; ++I) {
            auto* Target = S.Framebuffer.Colors[I];
            if (!Target) continue;
            VkClearAttachment Att{};
            Att.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            Att.colorAttachment = I;
            if (Target->Fmt.Integer) {
                for (unsigned C = 0; C < 4; ++C) {
                    if (Internal::IsSignedIntVkFormat(Target->Fmt.Attachment) ||
                        (Target->Gx2Format & 0xF00u) == 0x300u) {
                        Att.clearValue.color.int32[C] = static_cast<int32_t>(S.Raster.ClearColor[C]);
                    } else {
                        Att.clearValue.color.uint32[C] = static_cast<uint32_t>(std::max(0.0f, S.Raster.ClearColor[C]));
                    }
                }
            } else {
                uint32_t Bits[4]{};
                UnormBitWidths(Target->Fmt.Attachment, Bits);
                for (unsigned C = 0; C < 4; ++C) {
                    Att.clearValue.color.float32[C] = QuantizeUnorm(S.Raster.ClearColor[C], Bits[C]);
                }
            }
            Clears.push_back(Att);
        }
    }
    if (auto* D = S.Framebuffer.Depth) {
        VkImageAspectFlags Aspect = 0;
        if (Depth) Aspect |= VK_IMAGE_ASPECT_DEPTH_BIT;
        if (Stencil && D->Stencil) Aspect |= VK_IMAGE_ASPECT_STENCIL_BIT;
        if (Aspect) {
            VkClearAttachment Att{};
            Att.aspectMask = Aspect;
            Att.clearValue.depthStencil = {float(std::clamp(S.Raster.ClearDepth, 0.0, 1.0)),
                                           S.Raster.ClearStencil & 255u};
            Clears.push_back(Att);
        }
    }
    if (!Clears.empty()) {
        vkCmdClearAttachments(::SplatPortEngine::Renderer::Vulkan::GetCommandBuffer(), uint32_t(Clears.size()),
                              Clears.data(), 1, &Rect);
        for (const auto& C : Clears) {
            if (C.aspectMask & VK_IMAGE_ASPECT_COLOR_BIT) {
                ::SplatPortEngine::Renderer::Vulkan::NoteImageGpuWrite(S.Framebuffer.Colors[C.colorAttachment]->Img);
            } else {
                ::SplatPortEngine::Renderer::Vulkan::NoteImageGpuWrite(S.Framebuffer.Depth->Img);
            }
        }
    }
    if ((Depth || Stencil) && !S.Framebuffer.Depth && S.DepthTargetPtr && S.DepthTargetPtr->Img.Handle) {
        const VkImageAspectFlags Aspect = (Depth ? VK_IMAGE_ASPECT_DEPTH_BIT : 0u) |
                                          ((Stencil && S.DepthTargetPtr->Stencil) ? VK_IMAGE_ASPECT_STENCIL_BIT : 0u);
        if (Aspect) {
            Internal::EndRendering();
            ::SplatPortEngine::Renderer::Vulkan::BarrierIfDirty();
            const VkClearDepthStencilValue Val{float(std::clamp(S.Raster.ClearDepth, 0.0, 1.0)),
                                               S.Raster.ClearStencil & 255u};
            const VkImageSubresourceRange Range{Aspect, 0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS};
            vkCmdClearDepthStencilImage(::SplatPortEngine::Renderer::Vulkan::GetCommandBuffer(),
                                        S.DepthTargetPtr->Img.Handle, VK_IMAGE_LAYOUT_GENERAL, &Val, 1, &Range);
            ::SplatPortEngine::Renderer::Vulkan::NoteImageGpuWrite(S.DepthTargetPtr->Img);
        }
    }
}

void ClearColor(float R, float G, float B, float A) {
    Internal::State().Raster.ClearColor = {R, G, B, A};
    ClearBound(true, false, false);
}

void ClearDepthStencil(float Depth, uint8_t Stencil, uint32_t ClearMode) {
    auto& S = Internal::State();
    if (ClearMode & ClearFlag::Depth) S.Raster.ClearDepth = Depth;
    if (ClearMode & ClearFlag::Stencil) S.Raster.ClearStencil = Stencil;
    if (ClearMode & (ClearFlag::Depth | ClearFlag::Stencil)) {
        ClearBound(false, (ClearMode & ClearFlag::Depth) != 0u, (ClearMode & ClearFlag::Stencil) != 0u);
    }
}

void ClearDepthBuffer(uint32_t DbAddr, uint8_t* Mem, float Depth, uint8_t Stencil, uint32_t ClearMode,
                      const uint8_t* Descriptor) {
    auto& S = Internal::State();
    if (ClearMode & ClearFlag::Depth) S.Raster.ClearDepth = Depth;
    if (ClearMode & ClearFlag::Stencil) S.Raster.ClearStencil = Stencil;
    if (!DbAddr || !::SplatPortEngine::Renderer::Vulkan::IsDeviceReady()) {
        ClearDepthStencil(Depth, Stencil, ClearMode);
        return;
    }
    if (!(ClearMode & (ClearFlag::Depth | ClearFlag::Stencil))) return;

    std::array<uint8_t, DepthBufferOffset::SizeOf> Desc{};
    std::copy_n(Descriptor ? Descriptor : Mem + DbAddr, Desc.size(), Desc.data());
    const ColorImageKey NamedKey = Internal::BuildColorImageKey(DbAddr, Mem, Desc.data());
    const uint32_t FirstSlice = NamedKey[6];
    const uint32_t Layers = std::max(1u, Internal::ReadDescriptorWord(Desc.data(), SurfaceOffset::Depth));
    if (FirstSlice >= Layers) return;
    const uint32_t SliceCount = std::min(std::max(1u, NamedKey[7]), Layers - FirstSlice);
    const uint64_t EndSlice = uint64_t(FirstSlice) + SliceCount;

    auto* const Bound = S.DepthTargetPtr;
    const ColorImageKey SavedKey = S.DepthTargetKey;
    const FramebufferState Fb = S.Framebuffer;
    const uint32_t FboId = S.CurrentFboId;
    SetDepthBuffer(DbAddr, Mem, Desc.data());
    auto WriteWord = [&](uint32_t Offset, uint32_t Value) {
        for (unsigned I = 0u; I < 4u; ++I) Desc[Offset + I] = static_cast<uint8_t>(Value >> (24u - I * 8u));
    };
    WriteWord(DepthBufferOffset::ViewNumSlices, 1u);
    for (uint32_t Slice = 0u; Slice < SliceCount; ++Slice) {
        WriteWord(DepthBufferOffset::ViewFirstSlice, FirstSlice + Slice);
        SetDepthBuffer(DbAddr, Mem, Desc.data());
    }
    S.DepthTargetPtr = Bound;
    S.DepthTargetKey = SavedKey;
    S.Framebuffer = Fb;
    S.CurrentFboId = FboId;

    Internal::EndRendering();
    VkCommandBuffer Cb = ::SplatPortEngine::Renderer::Vulkan::GetCommandBuffer();
    ::SplatPortEngine::Renderer::Vulkan::BarrierIfDirty();
    const VkClearDepthStencilValue Value{float(std::clamp(double(Depth), 0.0, 1.0)), Stencil};
    ColorImageKey SearchKey{};
    SearchKey[0] = NamedKey[0];
    for (auto It = S.DepthMap.lower_bound(SearchKey); It != S.DepthMap.end() && It->first[0] == NamedKey[0]; ++It) {
        auto& [Key, Target] = *It;
        if (!std::equal(Key.begin(), Key.begin() + 6, NamedKey.begin()) || Key[8] != NamedKey[8]) continue;
        if (Key[6] < FirstSlice || uint64_t(Key[6]) + std::max(1u, Key[7]) > EndSlice || !Target.Img.Handle) continue;
        VkImageAspectFlags Aspect = 0;
        if (ClearMode & ClearFlag::Depth) Aspect |= VK_IMAGE_ASPECT_DEPTH_BIT;
        if ((ClearMode & ClearFlag::Stencil) && Target.Stencil) Aspect |= VK_IMAGE_ASPECT_STENCIL_BIT;
        if (!Aspect) continue;
        const VkImageSubresourceRange Range{Aspect, 0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS};
        vkCmdClearDepthStencilImage(Cb, Target.Img.Handle, VK_IMAGE_LAYOUT_GENERAL, &Value, 1, &Range);
        ::SplatPortEngine::Renderer::Vulkan::NoteImageGpuWrite(Target.Img);
    }
}

void ClearBuffers(float R, float G, float B, float A, float Depth, uint8_t Stencil) {
    auto& S = Internal::State();
    S.Raster.ClearColor = {R, G, B, A};
    S.Raster.ClearDepth = Depth;
    S.Raster.ClearStencil = Stencil;
    ClearBound(true, true, true);
}

void ClearColorBuffer(uint32_t CbAddr, uint8_t* Mem, float R, float G, float B, float A, const uint8_t* Descriptor) {
    if ((!CbAddr && !Descriptor) || !::SplatPortEngine::Renderer::Vulkan::IsDeviceReady()) {
        ClearColor(R, G, B, A);
        return;
    }
    auto& S = Internal::State();
    S.Raster.ClearColor = {R, G, B, A};
    auto* const Bound = S.ColorTargets[0];
    const ColorImageKey SavedKey = S.ColorTargetKeys[0];
    const FramebufferState Fb = S.Framebuffer;
    const uint32_t FboId = S.CurrentFboId;
    SetColorBuffer(CbAddr, Mem, Descriptor, 0);
    ColorTarget* Target = S.ColorTargets[0];
    S.ColorTargets[0] = Bound;
    S.ColorTargetKeys[0] = SavedKey;
    S.Framebuffer = Fb;
    S.CurrentFboId = FboId;
    if (!Target || !Target->Img.Handle || Target->Fmt.Compressed) return;

    VkClearColorValue Value{};
    if (Target->Fmt.Integer) {
        for (unsigned C = 0; C < 4u; ++C) {
            if (Internal::IsSignedIntVkFormat(Target->Fmt.Attachment) || (Target->Gx2Format & 0xF00u) == 0x300u)
                Value.int32[C] = static_cast<int32_t>(S.Raster.ClearColor[C]);
            else
                Value.uint32[C] = static_cast<uint32_t>(std::max(0.0f, S.Raster.ClearColor[C]));
        }
    } else {
        uint32_t Bits[4]{};
        UnormBitWidths(Target->Fmt.Attachment, Bits);
        for (unsigned C = 0; C < 4u; ++C) Value.float32[C] = QuantizeUnorm(S.Raster.ClearColor[C], Bits[C]);
    }
    ::SplatPortEngine::Renderer::Vulkan::DebugDiag::NoteClear("ClearCB", Target->Id, true, S.TargetMasks, false, R, G,
                                                              B, A, 0.0, Target->Width, Target->Height);
    Internal::ClearImageColor(Target->Img, Value);
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2
