#include "Backends/Vulkan/Backend.hpp"
#include "Backends/Vulkan/Gx2/Gx2EngineApi.hpp"

namespace SplatPortEngine::Renderer::Backends {

void Backend::SetViewport(float X, float Y, float W, float H, float NearZ, float FarZ) {
    Backends::Gx2::SetViewport(X, Y, W, H, NearZ, FarZ);
}
void Backend::SetScissor(uint32_t X, uint32_t Y, uint32_t W, uint32_t H) {
    Backends::Gx2::SetScissor(X, Y, W, H);
}
void Backend::SetDepthStencilControl(bool DepthTest, bool DepthWrite, uint32_t Gx2Cmp) {
    Backends::Gx2::SetDepthStencilControl(DepthTest, DepthWrite, Gx2Cmp);
}
void Backend::SetPolygonControl(uint32_t FrontFace, bool CullFront, bool CullBack) {
    Backends::Gx2::SetPolygonControl(FrontFace, CullFront, CullBack);
}
void Backend::SetBlendControl(bool BlendEnable, uint32_t SrcColor, uint32_t DstColor, uint32_t ColorCombine,
                              uint32_t SrcAlpha, uint32_t DstAlpha, uint32_t AlphaCombine) {
    Backends::Gx2::SetBlendControl(BlendEnable, SrcColor, DstColor, ColorCombine, SrcAlpha, DstAlpha, AlphaCombine);
}
void Backend::SetColorWrite(bool Enable) {
    Backends::Gx2::SetColorWrite(Enable);
}
void Backend::SetColorControl(uint32_t, uint32_t) {}
void Backend::SetTargetChannelMasks(uint32_t Masks) {
    Backends::Gx2::SetTargetChannelMasks(Masks);
}
void Backend::SetSpecialState(uint32_t State, bool Enable) {
    Backends::Gx2::SetSpecialState(State, Enable);
}
void Backend::SetCullOnlyControl(uint32_t) {}
void Backend::SetDepthOnlyControl(bool) {}
void Backend::SetPolygonOffset(float, float) {}
void Backend::SetLineWidth(float) {}
void Backend::SetPointSize(float) {}
void Backend::SetPointLimits(float, float) {}
void Backend::SetStencilMask(uint8_t, uint8_t) {}
void Backend::SetRasterizerClipControl(bool, bool) {}
void Backend::SetRasterizerClipControlEx(bool, bool, uint32_t) {}
void Backend::SetRasterizerClipControlHalfZ(bool) {}
void Backend::SetPrimitiveRestartIndex(uint32_t) {}
void Backend::SetMaxTessellationLevel(float) {}
void Backend::SetMinTessellationLevel(float) {}
void Backend::SetTessellation(uint32_t) {}
void Backend::SetAaMask(uint8_t, uint8_t, uint8_t, uint8_t) {}
void Backend::SetAaMode(uint32_t) {}
void Backend::SetAaModeEx(uint32_t, uint32_t) {}
void Backend::SetAlphaToMask(bool) {}
void Backend::SetAlphaTest(bool, uint32_t, float) {}
void Backend::SetSamplerComparison(uint32_t NativeSlot, bool Compare) {
    Backends::Gx2::SetSamplerComparison(NativeSlot, Compare);
}
void Backend::ApplyRegisters(const Renderer::Gx2::RegisterWrite* Writes, size_t Count) {
    Backends::Gx2::ApplyRegisters(Writes, Count);
}
uint32_t Backend::GetRegister(uint32_t Index) {
    return Backends::Gx2::GetRegister(Index);
}

void Backend::InitAaMaskReg(uint32_t, uint8_t, uint8_t, uint8_t, uint8_t, uint8_t*) {}
void Backend::GetAaMaskReg(uint32_t, uint8_t*) {}
void Backend::SetAaMaskReg(uint32_t, uint8_t*) {}
void Backend::InitAlphaTestReg(uint32_t, bool, uint32_t, float, uint8_t*) {}
void Backend::GetAlphaTestReg(uint32_t, uint8_t*) {}
void Backend::SetAlphaTestReg(uint32_t, uint8_t*) {}
void Backend::InitAlphaToMaskReg(uint32_t, bool, uint8_t*) {}
void Backend::GetAlphaToMaskReg(uint32_t, uint8_t*) {}
void Backend::SetAlphaToMaskReg(uint32_t, uint8_t*) {}
void Backend::InitBlendConstantColorReg(uint32_t, float, float, float, float, uint8_t*) {}
void Backend::GetBlendConstantColorReg(uint32_t, uint8_t*) {}
void Backend::SetBlendConstantColorReg(uint32_t, uint8_t*) {}
void Backend::SetBlendConstantColor(float, float, float, float) {}
void Backend::InitBlendControlReg(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t,
                                  uint8_t*) {}
void Backend::GetBlendControlReg(uint32_t, uint8_t*) {}
void Backend::SetBlendControlReg(uint32_t, uint8_t*) {}
void Backend::InitColorControlReg(uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::GetColorControlReg(uint32_t, uint8_t*) {}
void Backend::SetColorControlReg(uint32_t, uint8_t*) {}
void Backend::InitDepthStencilControlReg(uint32_t, bool, bool, uint32_t, uint8_t*) {}
void Backend::GetDepthStencilControlReg(uint32_t, uint8_t*) {}
void Backend::SetDepthStencilControlReg(uint32_t, uint8_t*) {}
void Backend::InitLineWidthReg(uint32_t, float, uint8_t*) {}
void Backend::GetLineWidthReg(uint32_t, uint8_t*) {}
void Backend::SetLineWidthReg(uint32_t, uint8_t*) {}
void Backend::InitPointLimitsReg(uint32_t, float, float, uint8_t*) {}
void Backend::GetPointLimitsReg(uint32_t, uint8_t*) {}
void Backend::SetPointLimitsReg(uint32_t, uint8_t*) {}
void Backend::InitPointSizeReg(uint32_t, float, uint8_t*) {}
void Backend::GetPointSizeReg(uint32_t, uint8_t*) {}
void Backend::SetPointSizeReg(uint32_t, uint8_t*) {}
void Backend::InitPolygonControlReg(uint32_t, uint32_t, bool, bool, uint8_t*) {}
void Backend::GetPolygonControlReg(uint32_t, uint8_t*) {}
void Backend::SetPolygonControlReg(uint32_t, uint8_t*) {}
void Backend::InitPolygonOffsetReg(uint32_t, float, float, uint8_t*) {}
void Backend::GetPolygonOffsetReg(uint32_t, uint8_t*) {}
void Backend::SetPolygonOffsetReg(uint32_t, uint8_t*) {}
void Backend::InitScissorReg(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::GetScissorReg(uint32_t, uint8_t*) {}
void Backend::SetScissorReg(uint32_t, uint8_t*) {}
void Backend::InitStencilMaskReg(uint32_t, uint8_t, uint8_t, uint8_t*) {}
void Backend::GetStencilMaskReg(uint32_t, uint8_t*) {}
void Backend::SetStencilMaskReg(uint32_t, uint8_t*) {}
void Backend::InitTargetChannelMasksReg(uint32_t, uint32_t, uint8_t*) {}
void Backend::GetTargetChannelMasksReg(uint32_t, uint8_t*) {}
void Backend::SetTargetChannelMasksReg(uint32_t, uint8_t*) {}
void Backend::InitViewportReg(uint32_t, float, float, float, float, float, float, uint8_t*) {}
void Backend::GetViewportReg(uint32_t, uint8_t*) {}
void Backend::SetViewportReg(uint32_t, uint8_t*) {}

} // namespace SplatPortEngine::Renderer::Backends
