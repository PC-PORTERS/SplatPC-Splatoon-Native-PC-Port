#pragma once

#include <cstdint>

namespace SplatPortEngine::Renderer::Gx2 {

struct BlendFactors {
    uint32_t SrcColor{1};
    uint32_t DstColor{0};
    uint32_t ColorCombine{0};
    uint32_t SrcAlpha{1};
    uint32_t DstAlpha{0};
    uint32_t AlphaCombine{0};
};

// Render target color/blend state as configured by GX2SetColorControl / GX2SetBlendControl.
struct ColorBlendState {
    uint32_t BlendEnableMask{0};
    bool ColorWrite{true};
    BlendFactors Target0{};

    void SetColorControl(uint32_t Mask, uint32_t ColorBufferEnable) {
        BlendEnableMask = Mask & 0xFFu;
        ColorWrite = ColorBufferEnable != 0u;
    }

    void SetBlendControl(uint32_t Target, uint32_t SrcColor, uint32_t DstColor, uint32_t CombColor,
                         uint32_t SeparateAlpha, uint32_t SrcAlpha, uint32_t DstAlpha, uint32_t CombAlpha) {
        if (Target != 0u) return;
        Target0.SrcColor = SrcColor;
        Target0.DstColor = DstColor;
        Target0.ColorCombine = CombColor;
        if (SeparateAlpha != 0u) {
            Target0.SrcAlpha = SrcAlpha;
            Target0.DstAlpha = DstAlpha;
            Target0.AlphaCombine = CombAlpha;
        } else {
            Target0.SrcAlpha = SrcColor;
            Target0.DstAlpha = DstColor;
            Target0.AlphaCombine = CombColor;
        }
    }

    bool BlendTarget0() const { return (BlendEnableMask & 1u) != 0u; }
};

} // namespace SplatPortEngine::Renderer::Gx2
