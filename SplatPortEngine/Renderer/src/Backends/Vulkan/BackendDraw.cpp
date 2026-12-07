#include "Backends/Vulkan/Backend.hpp"
#include "Backends/Vulkan/Gx2/Gx2EngineApi.hpp"

namespace SplatPortEngine::Renderer::Backends {

void Backend::DrawArrays(uint32_t PrimType, uint32_t Count, uint32_t FirstVertex, uint8_t* Mem, uint32_t Instances,
                         uint32_t FirstInstance) {
    Backends::Gx2::DrawArrays(PrimType, Count, FirstVertex, Mem, Instances, FirstInstance);
}
void Backend::DrawIndexed(uint32_t PrimType, uint32_t Count, uint32_t IndexType, uint32_t IdxGuestAddr,
                          uint32_t FirstVertex, uint8_t* Mem, uint32_t Instances, uint32_t FirstInstance) {
    Backends::Gx2::DrawIndexed(PrimType, Count, IndexType, IdxGuestAddr, FirstVertex, Mem, Instances, FirstInstance);
}
void Backend::DrawEx(uint32_t, uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::DrawEx2(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::DrawIndexedEx(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::DrawIndexedEx2(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::DrawIndexedImmediateEx(uint32_t, uint32_t, uint32_t, const uint32_t*, uint32_t, uint32_t) {}
void Backend::DrawStreamOut() {}
void Backend::DispatchCompute(uint32_t, uint32_t, uint32_t) {}
void Backend::RDrawIndexed(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::RDrawIndexedImmediate(uint32_t, uint32_t, uint32_t, const uint32_t*, uint32_t) {}
void Backend::FlushPendingStreamouts(uint8_t* Mem) {
    Backends::Gx2::FlushPendingStreamouts(Mem);
}

void Backend::SetScanFormat(bool Gamepad, uint32_t Format) {
    Backends::Gx2::SetScanFormat(Gamepad, Format);
}
void Backend::CopyColorBufferToScanBuffer(uint32_t CbAddr, uint32_t ScanTarget, uint8_t* Mem,
                                          const uint8_t* Descriptor) {
    Backends::Gx2::CopyToScanBuffer(CbAddr, ScanTarget, Mem, Descriptor);
}
void Backend::CopyToScanBuffer(uint32_t CbAddr, uint32_t ScanTarget, uint8_t* Mem, const uint8_t* Descriptor) {
    Backends::Gx2::CopyToScanBuffer(CbAddr, ScanTarget, Mem, Descriptor);
}

void Backend::PresentFrame(void* SdlWindow, bool GamepadMode) {
    Backends::Gx2::PresentFrame(SdlWindow, GamepadMode);
}

void Backend::RequestPhoto() {
    Backends::Gx2::RequestPhoto();
}
uint32_t Backend::GetScanDrcSourceId() {
    return Backends::Gx2::GetScanDrcSourceId();
}
uint64_t Backend::GetCompletedSerial() {
    return Backends::Gx2::GetCompletedSerial();
}
void Backend::SwapScanBuffers() {}
void Backend::WaitForFlip() {}
void Backend::WaitForFreeScanBuffer() {}
void Backend::WaitForVsync() {}
void Backend::SetTvBuffer(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::SetDrcBuffer(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::SetTvEnable(bool) {}
void Backend::SetDrcEnable(bool) {}
void Backend::SetTvScale(uint32_t, uint32_t) {}
void Backend::SetDrcScale(uint32_t, uint32_t) {}
void Backend::SetTvGamma(float) {}
void Backend::SetDrcGamma(float) {}
float Backend::GetTvGamma() {
    return 2.2f;
}
float Backend::GetDrcGamma() {
    return 2.2f;
}
void Backend::GetTvGammaEx(uint32_t, uint8_t*) {}
void Backend::GetDrcGammaEx(uint32_t, uint8_t*) {}
uint32_t Backend::GetSystemTvAspectRatio() {
    return 0;
}
uint32_t Backend::GetSystemTvScanMode() {
    return 4;
}
uint32_t Backend::GetSystemDrcMode() {
    return 0;
}
uint32_t Backend::GetSystemDrcScanMode() {
    return 0;
}
uint32_t Backend::GetSystemTvStereoDisplayCapability() {
    return 0;
}
void Backend::SetTvStereoMode(uint32_t) {}
void Backend::SetVideoEncodingHint(uint32_t) {}
void Backend::SetSwapInterval(uint32_t) {}
uint32_t Backend::GetSwapInterval() {
    return 1;
}
uint32_t Backend::GetSwapStatus() {
    return 0;
}
void Backend::SetDrcConnectCallback(uint32_t, uint32_t, uint8_t*) {}
void Backend::MarkScanBufferCopied(uint32_t) {}
void Backend::ProtectLastFrame(bool) {}
void Backend::GetLastFrame(uint32_t, uint8_t*) {}
void Backend::GetLastFrameGamma(float* OutGamma) {
    if (OutGamma) *OutGamma = 2.2f;
}
uint32_t Backend::GetCurrentScanBuffer(uint32_t) {
    return 0;
}
void Backend::GetDrcVerticalInfo(uint32_t, uint8_t*) {}

} // namespace SplatPortEngine::Renderer::Backends
