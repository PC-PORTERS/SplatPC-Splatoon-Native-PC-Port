#include "Gx2/RenderApi.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkSync.hpp"

#include <algorithm>
#include <array>

namespace SplatPortEngine::Renderer::Backends::Gx2 {

void ClearDepthBuffer(uint32_t DbAddr, uint8_t* Mem, float Depth, uint8_t Stencil, uint32_t ClearMode,
                      const uint8_t* Descriptor) {
    auto& S = Internal::State();
    if (ClearMode & Renderer::Gx2::ClearFlag::Depth) S.Raster.ClearDepth = Depth;
    if (ClearMode & Renderer::Gx2::ClearFlag::Stencil) S.Raster.ClearStencil = Stencil;
    if (!DbAddr || !::SplatPortEngine::Renderer::Vulkan::IsDeviceReady()) {
        ClearDepthStencil(Depth, Stencil, ClearMode);
        return;
    }
    if (!(ClearMode & (Renderer::Gx2::ClearFlag::Depth | Renderer::Gx2::ClearFlag::Stencil))) return;

    std::array<uint8_t, Renderer::Gx2::DepthBufferOffset::SizeOf> Desc{};
    std::copy_n(Descriptor ? Descriptor : Mem + DbAddr, Desc.size(), Desc.data());
    const ColorImageKey NamedKey = Internal::BuildColorImageKey(DbAddr, Mem, Desc.data());
    const uint32_t FirstSlice = NamedKey[6];
    const uint32_t Layers =
        std::max(1u, Internal::ReadDescriptorWord(Desc.data(), Renderer::Gx2::SurfaceOffset::Depth));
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
    WriteWord(Renderer::Gx2::DepthBufferOffset::ViewNumSlices, 1u);
    for (uint32_t Slice = 0u; Slice < SliceCount; ++Slice) {
        WriteWord(Renderer::Gx2::DepthBufferOffset::ViewFirstSlice, FirstSlice + Slice);
        SetDepthBuffer(DbAddr, Mem, Desc.data());
    }
    S.DepthTargetPtr = Bound;
    S.DepthTargetKey = SavedKey;
    S.Framebuffer = Fb;
    S.CurrentFboId = FboId;

    const float ClearVal = float(std::clamp(double(Depth), 0.0, 1.0));
    ColorImageKey SearchKey{};
    SearchKey[0] = NamedKey[0];
    for (auto It = S.DepthMap.lower_bound(SearchKey); It != S.DepthMap.end() && It->first[0] == NamedKey[0]; ++It) {
        auto& [Key, Target] = *It;
        if (!std::equal(Key.begin(), Key.begin() + 6, NamedKey.begin()) || Key[8] != NamedKey[8]) continue;
        if (Key[6] < FirstSlice || uint64_t(Key[6]) + std::max(1u, Key[7]) > EndSlice || !Target.Img.Handle) continue;
        if (Internal::IsRenderingActive() && S.Framebuffer.Depth == &Target) Internal::EndRendering();
        if (ClearMode & Renderer::Gx2::ClearFlag::Depth) {
            Target.PendingDepthClear = true;
            Target.PendingClearDepth = ClearVal;
        }
        if ((ClearMode & Renderer::Gx2::ClearFlag::Stencil) && Target.Stencil) {
            Target.PendingStencilClear = true;
            Target.PendingClearStencil = Stencil;
        }
        S.HasPendingTargetClears = true;
    }
}

void ClearBuffers(float R, float G, float B, float A, float Depth, uint8_t Stencil) {
    auto& S = Internal::State();
    S.Raster.ClearColor = {R, G, B, A};
    S.Raster.ClearDepth = Depth;
    S.Raster.ClearStencil = Stencil;
    Internal::ClearBoundTargets(true, true, true);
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

    const VkClearColorValue Value = Internal::MakeTargetClearColor(*Target, S.Raster.ClearColor);
    if (Internal::IsRenderingActive() && S.Framebuffer.Valid) {
        for (unsigned I = 0; I < 8; ++I) {
            if (S.Framebuffer.Colors[I] == Target) {
                Internal::EndRendering();
                break;
            }
        }
    }
    Target->PendingClear = true;
    Target->PendingClearColor = Value;
    S.HasPendingTargetClears = true;
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2
