#include "Backends/Vulkan/Backend.hpp"
#include "Backends/Vulkan/Gx2/Gx2EngineApi.hpp"

namespace SplatPortEngine::Renderer::Backends {

void Backend::DebugCaptureStart(uint32_t, uint8_t*) {}
void Backend::DebugCaptureEnd() {}
void Backend::DebugCaptureFrame(uint32_t, uint8_t*) {}
void Backend::DebugCaptureFrames(uint32_t, uint32_t, uint8_t*) {}
void Backend::DebugTagUserString(const char*) {}
void Backend::TempDumpGpuResourceContext(uint32_t, uint8_t*) {}
void Backend::TempDumpResources() {}
uint32_t Backend::TempGetGpuVersion() {
    return 0;
}
uint32_t Backend::TempGetNonUserMemoryResourceCount() {
    return 0;
}
uint32_t Backend::TempGetResourceCount() {
    return 0;
}
uint32_t Backend::UdaGetLastAlert() {
    return 0;
}
void Backend::UdaResetAlertFireCount() {}
void Backend::UdaSetAlertEnable(bool) {}
void Backend::UdaSetAlertLevel(uint32_t) {}

bool Backend::RBufferExists(uint32_t, uint8_t*) {
    return false;
}
bool Backend::RSurfaceExists(uint32_t, uint8_t*) {
    return false;
}
uint32_t Backend::RCreateBuffer(uint32_t, uint32_t, uint8_t*) {
    return 0;
}
uint32_t Backend::RCreateBufferUserMemory(uint32_t, uint32_t, uint8_t*) {
    return 0;
}
uint32_t Backend::RCreateSurface(uint32_t, uint8_t*) {
    return 0;
}
uint32_t Backend::RCreateSurfaceUserMemory(uint32_t, uint8_t*) {
    return 0;
}
void Backend::RDestroyBufferEx(uint32_t, uint8_t*) {}
void Backend::RDestroySurfaceEx(uint32_t, uint8_t*) {}
uint32_t Backend::RGetBufferAlignment(uint32_t, uint8_t*) {
    return 0;
}
uint32_t Backend::RGetBufferAllocationSize(uint32_t, uint8_t*) {
    return 0;
}
uint32_t Backend::RGetBufferGuardBandSize(uint32_t, uint8_t*) {
    return 0;
}
void Backend::RGetBufferName(uint32_t, uint32_t, uint8_t*) {}
void Backend::RSetBufferName(uint32_t, uint32_t, uint8_t*) {}
void Backend::RGetSurfaceName(uint32_t, uint32_t, uint8_t*) {}
void Backend::RSetSurfaceName(uint32_t, uint32_t, uint8_t*) {}
void Backend::RGetDebugOptions(uint32_t, uint8_t*) {}
void Backend::RSetDebugOptions(uint32_t, uint8_t*) {}
void Backend::RSetAllocator(uint32_t, uint8_t*) {}
void Backend::RSetAttributeBuffer(uint32_t, uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::RInitFetchShader(uint32_t, uint8_t*) {}
void Backend::RInvalidateBuffer(uint32_t, uint8_t*) {}
void Backend::RInvalidateMemory(uint32_t, uint32_t, uint8_t*) {}
void Backend::RInvalidateSurface(uint32_t, uint8_t*) {}
bool Backend::RIsUserMemory(uint32_t, uint8_t*) {
    return false;
}
void Backend::RLockBufferEx(uint32_t, uint8_t*) {}
void Backend::RLockBufferRegionEx(uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::RLockSurfaceEx(uint32_t, uint8_t*) {}
void Backend::RUnlockBufferEx(uint32_t, uint8_t*) {}
void Backend::RUnlockSurfaceEx(uint32_t, uint8_t*) {}
void Backend::RSetGeometryShaderInputRingBuffer(uint32_t, uint32_t, uint8_t*) {}
void Backend::RSetGeometryShaderOutputRingBuffer(uint32_t, uint32_t, uint8_t*) {}
void Backend::RSetGeometryUniformBlock(uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::RSetPixelUniformBlock(uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::RSetVertexUniformBlock(uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::RSetStreamOutBuffer(uint32_t, uint32_t, uint32_t, uint8_t*) {}

void Backend::FlushRenderer() {
    Backends::Gx2::FlushRenderer();
}

bool Backend::FinishRenderer() {
    return Backends::Gx2::FinishRenderer();
}

} // namespace SplatPortEngine::Renderer::Backends
