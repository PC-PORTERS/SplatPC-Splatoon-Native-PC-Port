#include "Gx2/RenderApi.hpp"

#include <cstring>

namespace SplatPortEngine::Renderer::Gx2 {

HostMemoryStats QueryHostMemoryStats() {
    return {};
}
bool SetDisplayResolution(uint32_t, uint32_t) {
    return true;
}
void InitRenderer() {}
void ShutdownRenderer() {}
void StartupWarmup(void (*Progress)(double)) {
    if (Progress) Progress(1.0);
}
void StartSplashWarmup() {}
void WaitCacheWrites(uint32_t) {}

void SetColorBuffer(uint32_t, uint8_t*, const uint8_t*, uint32_t) {}
void SetDepthBuffer(uint32_t, uint8_t*, const uint8_t*) {}
void SetTargetChannelMasks(uint32_t) {}
void SetSpecialState(uint32_t, bool) {}

void ClearColor(float, float, float, float) {}
void ClearDepthStencil(float, uint8_t, uint32_t) {}
void ClearBuffers(float, float, float, float, float, uint8_t) {}
void ClearColorBuffer(uint32_t, uint8_t*, float, float, float, float, const uint8_t*) {}
void ClearDepthBuffer(uint32_t, uint8_t*, float, uint8_t, uint32_t, const uint8_t*) {}

void SetViewport(float, float, float, float, float, float) {}
void SetScissor(uint32_t, uint32_t, uint32_t, uint32_t) {}
void SetDepthStencilControl(bool, bool, uint32_t) {}
void SetPolygonControl(uint32_t, bool, bool) {}
void SetBlendControl(bool, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t) {}
void SetColorWrite(bool) {}
void SetSamplerComparison(uint32_t, bool) {}
void ApplyRegisters(const RegisterWrite*, size_t) {}
uint32_t GetRegister(uint32_t) {
    return 0;
}

void InvalidateTextures(uint32_t, uint32_t) {}
void UploadTexture(uint32_t, uint32_t, uint8_t*, const uint8_t*) {}
void BindTexture(uint32_t, uint32_t, uint8_t*, const uint8_t*) {}

void SaveContextState(uint32_t) {}
void RestoreContextState(uint32_t, uint8_t*) {}
void CopySurface(const uint8_t*, uint32_t, uint32_t, const uint8_t*, uint32_t, uint32_t, uint8_t*) {}

void SetScanFormat(bool, uint32_t) {}
void CopyToScanBuffer(uint32_t, uint32_t, uint8_t*, const uint8_t*) {}
void PresentFrame(void*, bool) {}
void RequestPhoto() {}
uint32_t GetScanDrcSourceId() {
    return 0;
}
uint64_t GetCompletedSerial() {
    return 0;
}

void SaveFetchShader(uint32_t, uint32_t, uint32_t, uint8_t*) {}
void SetActiveFetchShader(uint32_t) {}
uint32_t GetActiveFetchShader() {
    return 0;
}
void StoreFetchAttributes(uint32_t, const std::vector<R700FetchAttribute>&) {}
void StoreFetchAttributes(uint32_t, const std::vector<R700FetchAttribute>&, const uint8_t*, uint32_t) {}
bool IsFetchProgramCurrent(uint32_t, const uint8_t*, uint32_t) {
    return false;
}
uint32_t GetActiveFetchAttributeCount() {
    return 0;
}
void SetAttribBuffer(uint32_t, uint32_t, uint32_t, uint32_t) {}
void SetVertexShader(uint32_t, uint8_t*) {}
void SetPixelShader(uint32_t, uint8_t*) {}
void SetUniformReg(bool, uint32_t, uint32_t, uint32_t, uint8_t*) {}
void SetUniformWords(bool, uint32_t, const uint32_t*, uint32_t) {}
uint32_t GetUniformWord(bool, uint32_t) {
    return 0;
}
void SetUniformBlock(bool, uint32_t, uint32_t, uint32_t, uint8_t*) {}

void DrawArrays(uint32_t, uint32_t, uint32_t, uint8_t*, uint32_t, uint32_t) {}
void DrawIndexed(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint8_t*, uint32_t, uint32_t) {}

void QueryBegin(uint32_t, uint32_t, uint8_t*) {}
void QueryEnd(uint32_t, uint32_t, uint8_t*) {}
bool QueryResult(uint32_t Address, uint32_t Output, uint8_t* Mem) {
    if (Output && Mem) std::memset(Mem + Output, 0, 8);
    (void)Address;
    return false;
}
void QueryPoll() {}
void QueryPollCompleted() {}
void QueryServiceWaiter() {}
void ConditionalBegin(uint32_t, uint32_t, bool, bool, uint8_t*) {}
void ConditionalEnd() {}

void FlushRenderer() {}
bool FinishRenderer() {
    return true;
}

} // namespace SplatPortEngine::Renderer::Gx2
