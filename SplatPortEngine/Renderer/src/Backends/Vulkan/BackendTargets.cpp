#include "Backends/Vulkan/Backend.hpp"
#include "Backends/Vulkan/Gx2/Gx2EngineApi.hpp"

namespace SplatPortEngine::Renderer::Backends {

void Backend::CalcSurfaceSizeAndAlignment(uint32_t, uint8_t*) {}
void Backend::CalcColorBufferAuxInfo(uint32_t, uint8_t*, uint32_t* OutSize, uint32_t* OutAlignment) {
    if (OutSize) *OutSize = 0;
    if (OutAlignment) *OutAlignment = 0;
}
void Backend::CalcDepthBufferHizInfo(uint32_t, uint8_t*, uint32_t* OutSize, uint32_t* OutAlignment) {
    if (OutSize) *OutSize = 0;
    if (OutAlignment) *OutAlignment = 0;
}
void Backend::CalcDrcSize(uint32_t, uint32_t, uint32_t, uint32_t* OutSize, uint32_t* OutUnknown) {
    if (OutSize) *OutSize = 0;
    if (OutUnknown) *OutUnknown = 0;
}
void Backend::CalcTvSize(uint32_t, uint32_t, uint32_t, uint32_t* OutSize, uint32_t* OutUnknown) {
    if (OutSize) *OutSize = 0;
    if (OutUnknown) *OutUnknown = 0;
}
bool Backend::CheckSurfaceUseVsFormat(uint32_t, uint32_t, uint8_t*) {
    return false;
}
bool Backend::SurfaceIsCompressed(uint32_t, uint8_t*) {
    return false;
}
uint32_t Backend::GetSurfaceFormatBits(uint32_t) {
    return 0;
}
uint32_t Backend::GetSurfaceMipPitch(uint32_t, uint32_t, uint8_t*) {
    return 0;
}
uint32_t Backend::GetSurfaceMipSliceSize(uint32_t, uint32_t, uint32_t, uint8_t*) {
    return 0;
}
uint32_t Backend::GetSurfaceSwizzle(uint32_t, uint8_t*) {
    return 0;
}
void Backend::SetSurfaceSwizzle(uint32_t, uint32_t, uint8_t*) {}
uint32_t Backend::GetSurfaceSwizzleOffset(uint32_t, uint8_t*) {
    return 0;
}
void Backend::SetColorBuffer(uint32_t CbAddr, uint8_t* Mem, const uint8_t* Descriptor, uint32_t Target) {
    Backends::Gx2::SetColorBuffer(CbAddr, Mem, Descriptor, Target);
}
void Backend::SetDepthBuffer(uint32_t DbAddr, uint8_t* Mem, const uint8_t* Descriptor) {
    Backends::Gx2::SetDepthBuffer(DbAddr, Mem, Descriptor);
}
void Backend::InitColorBufferRegs(uint32_t, uint8_t*) {}
void Backend::InitDepthBufferRegs(uint32_t, uint8_t*) {}
void Backend::InitDepthBufferHizEnable(uint32_t, bool, uint8_t*) {}
void Backend::InitDepthBufferRangeBase(uint32_t, uint32_t, uint8_t*) {}
void Backend::CopySurface(const uint8_t* Src, uint32_t SrcMip, uint32_t SrcSlice, const uint8_t* Dst, uint32_t DstMip,
                          uint32_t DstSlice, uint8_t* Mem) {
    Backends::Gx2::CopySurface(Src, SrcMip, SrcSlice, Dst, DstMip, DstSlice, Mem);
}
void Backend::CopySurfaceEx(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::ConvertDepthBufferToTextureSurface(uint32_t, uint32_t, uint8_t*) {}
void Backend::ExpandAaColorBuffer(uint32_t, uint8_t*) {}
void Backend::ExpandDepthBuffer(uint32_t, uint8_t*) {}
void Backend::ResolveAaColorBuffer(uint32_t, uint8_t*) {}
void Backend::SaveContextState(uint32_t ContextState) {
    Backends::Gx2::SaveContextState(ContextState);
}
void Backend::RestoreContextState(uint32_t ContextState, uint8_t* Mem) {
    Backends::Gx2::RestoreContextState(ContextState, Mem);
}
void Backend::SetContextState(uint32_t, uint8_t*) {}
void Backend::SetupContextStateEx(uint32_t, uint8_t*) {}
uint32_t Backend::GetContextStateDisplayList(uint32_t, uint8_t*) {
    return 0;
}
void Backend::SetDefaultState() {}

void Backend::ClearColor(float R, float G, float B, float A) {
    Backends::Gx2::ClearColor(R, G, B, A);
}
void Backend::ClearDepthStencilEx(float Depth, uint8_t Stencil, uint32_t ClearMode) {
    Backends::Gx2::ClearDepthStencil(Depth, Stencil, ClearMode);
}
void Backend::ClearBuffersEx(uint32_t, uint32_t, uint8_t*) {}
void Backend::ClearColorBuffer(uint32_t CbAddr, uint8_t* Mem, float R, float G, float B, float A,
                               const uint8_t* Descriptor) {
    Backends::Gx2::ClearColorBuffer(CbAddr, Mem, R, G, B, A, Descriptor);
}
void Backend::ClearDepthBuffer(uint32_t DbAddr, uint8_t* Mem, float Depth, uint8_t Stencil, uint32_t ClearMode,
                               const uint8_t* Descriptor) {
    Backends::Gx2::ClearDepthBuffer(DbAddr, Mem, Depth, Stencil, ClearMode, Descriptor);
}
void Backend::ClearBuffers(float R, float G, float B, float A, float Depth, uint8_t Stencil) {
    Backends::Gx2::ClearBuffers(R, G, B, A, Depth, Stencil);
}
void Backend::SetClearDepth(float) {}
void Backend::SetClearDepthStencil(float, uint8_t) {}
void Backend::SetClearStencil(uint8_t) {}

} // namespace SplatPortEngine::Renderer::Backends
