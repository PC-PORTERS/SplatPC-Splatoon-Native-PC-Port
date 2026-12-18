#include "Gx2/RenderApi.hpp"
#include "Gx2/Surface.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"

#include <algorithm>
#include <cstring>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

void ApplyChannelMasks() {
    auto& S = State();
    const uint32_t Effective = S.ColorWrite ? S.TargetMasks : 0u;
    for (unsigned I = 0; I < 8; ++I) S.Raster.ColorMask[I] = static_cast<uint8_t>((Effective >> (4u * I)) & 15u);
}

static void UpdateNativeViewport() {
    auto& S = State();
    auto ReadF = [&](uint32_t Reg) {
        float V = 0.0f;
        std::memcpy(&V, &S.Regs[Reg], 4);
        return V;
    };
    const float X = ReadF(0xA110u) - ReadF(0xA10Fu), W = 2.0f * ReadF(0xA10Fu);
    float Y = ReadF(0xA112u) + ReadF(0xA111u), H = -2.0f * ReadF(0xA111u);
    const bool HalfZ = (S.Regs[0xA204u] & (1u << 19)) != 0u;
    const float NearZ = ReadF(0xA114u) - (HalfZ ? 0.0f : ReadF(0xA113u)), FarZ = ReadF(0xA114u) + ReadF(0xA113u);
    const bool Inverted = H < 0.0f;
    if (Inverted) {
        Y += H;
        H = -H;
    }
    S.Raster.ClipUpperLeft = !Inverted;
    const int32_t Vw = static_cast<int32_t>(W), Vh = static_cast<int32_t>(H);
    if (Vw >= 0 && Vh >= 0) S.Raster.Viewport = {static_cast<int32_t>(X), static_cast<int32_t>(Y), Vw, Vh};
    S.Raster.DepthRange = {std::clamp(double(NearZ), 0.0, 1.0), std::clamp(double(FarZ), 0.0, 1.0)};
}

void ApplyNativeRasterRegisters(const Renderer::Gx2::RegisterWrite* Writes, size_t Count) {
    auto& S = State();
    bool Mask = false, Blend = false, ColorCtrl = false, Alpha = false, Point = false;
    uint8_t BlendCtrlMask = 0;
    bool Restart = false, Viewport = false, Scissor = false, Stencil = false, Polygon = false, Offset = false;
    for (size_t I = 0; I < Count; ++I) {
        const uint32_t R = Writes[I].Index;
        if (R == 0xA08Eu)
            Mask = true;
        else if (R >= 0xA105u && R <= 0xA108u)
            Blend = true;
        else if (R >= 0xA1E0u && R <= 0xA1E7u)
            BlendCtrlMask |= static_cast<uint8_t>(1u << (R - 0xA1E0u));
        else if (R == 0xA202u)
            ColorCtrl = true;
        else if (R == 0xA351u)
            Alpha = true;
        else if (R == 0xA280u)
            Point = true;
        else if (R == 0xA103u || R == 0xA2A5u)
            Restart = true;
        else if ((R >= 0xA10Fu && R <= 0xA114u) || R == 0xA204u)
            Viewport = true;
        else if (R == 0xA090u || R == 0xA091u)
            Scissor = true;
        else if (R == 0xA200u || R == 0xA10Cu || R == 0xA10Du)
            Stencil = true;
        else if (R == 0xA205u)
            Polygon = true;
        else if (R >= 0xA37Fu && R <= 0xA383u)
            Offset = true;
    }
    auto ReadF = [&](uint32_t Reg) {
        float V = 0.0f;
        std::memcpy(&V, &S.Regs[Reg], 4);
        return V;
    };
    if (Mask) SetTargetChannelMasks(S.Regs[0xA08Eu]);
    if (Blend) S.Raster.BlendColor = {ReadF(0xA105u), ReadF(0xA106u), ReadF(0xA107u), ReadF(0xA108u)};
    if (BlendCtrlMask || ColorCtrl) {
        ++S.PipelineRegGen;
        for (unsigned Target = 0u; Target < 8u; ++Target) {
            if (!(BlendCtrlMask & (1u << Target))) continue;
            const uint32_t W = S.Regs[0xA1E0u + Target];
            const bool Separate = ((W >> 29) & 1u) != 0u;
            const uint32_t Src = W & 0x1Fu, Dst = (W >> 8) & 0x1Fu, Combine = (W >> 5) & 7u;
            auto& B = S.Raster.TargetBlends[Target];
            B.SrcRgb = Gx2BlendFactorToVk(Src);
            B.DstRgb = Gx2BlendFactorToVk(Dst);
            B.EqRgb = Gx2BlendOpToVk(Combine);
            B.SrcAlpha = Gx2BlendFactorToVk(Separate ? ((W >> 16) & 0x1Fu) : Src);
            B.DstAlpha = Gx2BlendFactorToVk(Separate ? ((W >> 24) & 0x1Fu) : Dst);
            B.EqAlpha = Gx2BlendOpToVk(Separate ? ((W >> 21) & 7u) : Combine);
        }
        if (ColorCtrl) {
            const uint32_t Color = S.Regs[0xA202u];
            S.Raster.BlendMask = static_cast<uint8_t>((Color >> 8) & 0xFFu);
            S.Raster.Blend = (S.Raster.BlendMask != 0u);
            S.Raster.LogicOp = static_cast<uint8_t>((Color >> 16) & 0xFFu);
            S.ColorWrite = ((Color >> 4) & 7u) != 1u;
            ApplyChannelMasks();
        }
    }
    if (Alpha) S.Raster.AlphaToCoverage = (S.Regs[0xA351u] & 1u) != 0u;
    if (Point) S.Raster.PointSize = std::max(0.125f, float(S.Regs[0xA280u] >> 16) / 8.0f);
    if (Restart) {
        S.Raster.RestartIndex = S.Regs[0xA103u];
        S.Raster.PrimitiveRestart = (S.Regs[0xA2A5u] & 1u) != 0u;
    }
    if (Viewport) UpdateNativeViewport();
    if (Scissor) {
        const uint32_t Tl = S.Regs[0xA090u], Br = S.Regs[0xA091u];
        const uint32_t X = Tl & 0x3FFFu, Y = (Tl >> 16) & 0x3FFFu;
        const uint32_t Right = Br & 0x3FFFu, Bottom = (Br >> 16) & 0x3FFFu;
        S.Raster.ScissorTest = true;
        S.Raster.Scissor = {int32_t(X), int32_t(Y), int32_t(Right >= X ? Right - X : 0u),
                            int32_t(Bottom >= Y ? Bottom - Y : 0u)};
    }
    if (Stencil) {
        const uint32_t W = S.Regs[0xA200u];
        const bool Active = S.Raster.DepthTest || S.Raster.StencilTest;
        S.Raster.DepthTest = (W & 2u) != 0u;
        S.Raster.DepthWrite = (W & 4u) != 0u;
        S.Raster.DepthFunc = Gx2CompareToVk((W >> 4) & 7u);
        S.Raster.StencilTest = (W & 1u) != 0u;
        for (unsigned Face = 0; Face < 2; ++Face) {
            const bool Back = Face && (W & 128u);
            const uint32_t MaskWord = S.Regs[0xA10Cu + unsigned(Back)];
            auto& F = Face ? S.Raster.Back : S.Raster.Front;
            F.Func = Gx2CompareToVk((W >> (Back ? 20 : 8)) & 7u);
            F.Ref = MaskWord & 255u;
            F.Mask = (MaskWord >> 8) & 255u;
            F.Fail = StencilOpToVk((W >> (Back ? 23 : 11)) & 7u);
            F.ZFail = StencilOpToVk((W >> (Back ? 29 : 17)) & 7u);
            F.ZPass = StencilOpToVk((W >> (Back ? 26 : 14)) & 7u);
            F.WriteMask = (MaskWord >> 16) & 255u;
        }
        if (Active != (S.Raster.DepthTest || S.Raster.StencilTest)) BindTargetFramebuffer();
    }
    if (Polygon) {
        const uint32_t W = S.Regs[0xA205u];
        SetPolygonControl((W >> 2) & 1u, (W & 1u) != 0u, (W & 2u) != 0u);
        S.Raster.PolygonOffsetFill = (W & 0x1800u) != 0u;
        S.Raster.PolygonOffsetLine = S.Raster.PolygonOffsetPoint = (W & 0x2000u) != 0u;
    }
    if (Offset || Polygon) {
        const uint32_t W = S.Regs[0xA205u];
        const bool BackOnly = ((W & 0x1000u) != 0u) && (((W & 0x800u) == 0u) || (W & 1u) != 0u);
        const uint32_t ScaleReg = (BackOnly && (S.Regs[0xA382u] || S.Regs[0xA383u])) ? 0xA382u : 0xA380u;
        S.Raster.OffsetFactor = ReadF(ScaleReg) / 16.0f;
        S.Raster.OffsetUnits = ReadF(ScaleReg + 1u);
        S.Raster.OffsetClamp = ReadF(0xA37Fu);
    }
    ++S.RegGeneration;
}

void UpdateViewportFromRegisters() {
    UpdateNativeViewport();
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal

namespace SplatPortEngine::Renderer::Backends::Gx2 {

void SetViewport(float X, float Y, float W, float H, float NearZ, float FarZ) {
    auto Bits = [](float V) {
        uint32_t B = 0;
        std::memcpy(&B, &V, 4);
        return B;
    };
    auto& S = Internal::State();
    const uint32_t NewXs = Bits(W * 0.5f), NewYs = Bits(-H * 0.5f);
    if (S.Regs[0xA10Fu] != NewXs || S.Regs[0xA111u] != NewYs) ++S.UfRegGeneration;
    S.Regs[0xA10Fu] = NewXs;
    S.Regs[0xA110u] = Bits(X + W * 0.5f);
    S.Regs[0xA111u] = NewYs;
    S.Regs[0xA112u] = Bits(Y + H * 0.5f);
    const bool HalfZ = (S.Regs[0xA204u] & (1u << 19)) != 0u;
    S.Regs[0xA113u] = Bits(HalfZ ? (FarZ - NearZ) : (FarZ - NearZ) * 0.5f);
    S.Regs[0xA114u] = Bits(HalfZ ? NearZ : (FarZ + NearZ) * 0.5f);
    ++S.RegGeneration;
    Internal::UpdateNativeViewport();
}

void SetScissor(uint32_t X, uint32_t Y, uint32_t W, uint32_t H) {
    auto Clamp = [](uint32_t V) { return uint32_t(std::clamp(int32_t(V), 0, 8192)); };
    const uint32_t Right = Clamp(X + W);
    const uint32_t Bottom = Clamp(Y + H);
    X = Clamp(X);
    Y = Clamp(Y);
    auto& S = Internal::State();
    S.Regs[0xA090u] = 0x80000000u | X | (Y << 16);
    S.Regs[0xA091u] = Right | (Bottom << 16);
    S.Raster.ScissorTest = true;
    S.Raster.Scissor = {int32_t(X), int32_t(Y), int32_t(Right >= X ? Right - X : 0u),
                        int32_t(Bottom >= Y ? Bottom - Y : 0u)};
    ++S.RegGeneration;
}

void SetDepthStencilControl(bool DepthTest, bool DepthWrite, uint32_t Gx2Cmp) {
    auto& S = Internal::State();
    const bool Changed = S.Raster.DepthTest != DepthTest || S.Raster.StencilTest;
    S.Raster.StencilTest = false;
    S.Regs[0xA200u] = (uint32_t(DepthTest) << 1) | (uint32_t(DepthWrite) << 2) | ((Gx2Cmp & 7u) << 4);
    S.Raster.DepthTest = DepthTest;
    if (DepthTest) S.Raster.DepthFunc = Internal::Gx2CompareToVk(Gx2Cmp);
    S.Raster.DepthWrite = DepthWrite;
    ++S.RegGeneration;
    if (Changed) Internal::BindTargetFramebuffer();
}

void SetPolygonControl(uint32_t FrontFace, bool CullFront, bool CullBack) {
    auto& S = Internal::State();
    ++S.RegGeneration;
    S.Raster.FrontFace = (FrontFace == static_cast<uint32_t>(Renderer::Gx2::FrontFaceMode::Cw))
                             ? VK_FRONT_FACE_CLOCKWISE
                             : VK_FRONT_FACE_COUNTER_CLOCKWISE;
    S.Raster.Cull = CullFront || CullBack;
    if (CullFront && CullBack)
        S.Raster.CullFace = VK_CULL_MODE_FRONT_AND_BACK;
    else if (CullBack)
        S.Raster.CullFace = VK_CULL_MODE_BACK_BIT;
    else if (CullFront)
        S.Raster.CullFace = VK_CULL_MODE_FRONT_BIT;
}

void SetBlendControl(bool BlendEnable, uint32_t SrcColor, uint32_t DstColor, uint32_t ColorCombine, uint32_t SrcAlpha,
                     uint32_t DstAlpha, uint32_t AlphaCombine) {
    auto& S = Internal::State();
    auto& R = S.Raster;
    ++S.RegGeneration;
    ++S.PipelineRegGen;
    R.Blend = BlendEnable;
    R.BlendMask = BlendEnable ? 1u : 0u;
    S.Regs[0xA202u] = (S.Regs[0xA202u] & ~0xFF00u) | (uint32_t(R.BlendMask) << 8);
    if (!BlendEnable) return;
    S.Regs[0xA1E0u] = (SrcColor & 0x1Fu) | ((ColorCombine & 7u) << 5) | ((DstColor & 0x1Fu) << 8) | (1u << 29) |
                      ((SrcAlpha & 0x1Fu) << 16) | ((AlphaCombine & 7u) << 21) | ((DstAlpha & 0x1Fu) << 24);
    auto& B = R.TargetBlends[0];
    B.SrcRgb = Internal::Gx2BlendFactorToVk(SrcColor), B.DstRgb = Internal::Gx2BlendFactorToVk(DstColor);
    B.EqRgb = Internal::Gx2BlendOpToVk(ColorCombine), B.SrcAlpha = Internal::Gx2BlendFactorToVk(SrcAlpha);
    B.DstAlpha = Internal::Gx2BlendFactorToVk(DstAlpha), B.EqAlpha = Internal::Gx2BlendOpToVk(AlphaCombine);
}

void SetColorWrite(bool Enable) {
    auto& S = Internal::State();
    S.ColorWrite = Enable;
    S.Regs[0xA202u] = (S.Regs[0xA202u] & ~(7u << 4)) | (Enable ? 0u : (1u << 4));
    Internal::ApplyChannelMasks();
    ++S.RegGeneration;
    ++S.PipelineRegGen;
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2
