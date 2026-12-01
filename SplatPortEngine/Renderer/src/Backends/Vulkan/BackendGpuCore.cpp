#include "Backends/Vulkan/Backend.hpp"
#include "Backends/Vulkan/Gx2/Gx2EngineApi.hpp"

namespace SplatPortEngine::Renderer::Backends {

void Backend::Init(uint32_t, uint8_t*) {}
void Backend::Shutdown() {}
void Backend::ResetGpu(uint32_t) {}
uint32_t Backend::GetMainCoreId() {
    return 0;
}
void Backend::Flush() {
    Backends::Gx2::FlushRenderer();
}
bool Backend::DrawDone() {
    return Backends::Gx2::FinishRenderer();
}
bool Backend::IsVideoOutReady() {
    return false;
}
void Backend::PrintGPUStatus() {}
void Backend::LogSetMisc(uint32_t, uint32_t) {}
void Backend::SetVerifyCallback(uint32_t, uint8_t*) {}
void Backend::SetVerifyLevel(uint32_t) {}
void Backend::SetDebugMode(uint32_t) {}
void Backend::SetDefaultAllocator(uint32_t, uint8_t*) {}
uint32_t Backend::GetDefaultAllocator(uint8_t*) {
    return 0;
}
void Backend::NotifyMemAlloc(uint32_t, uint32_t, uint8_t*) {}
void Backend::NotifyMemFree(uint32_t, uint32_t, uint8_t*) {}
uint32_t Backend::AllocateTilingApertureEx(uint32_t, uint8_t*) {
    return 0;
}
void Backend::FreeTilingAperture(uint32_t) {}
uint64_t Backend::GetGPUSystemClock() {
    return 0;
}
uint64_t Backend::CpuTimeToGpuTime(uint64_t CpuTime) {
    return CpuTime;
}
uint64_t Backend::GpuTimeToCpuTime(uint64_t GpuTime) {
    return GpuTime;
}
uint64_t Backend::GetLastSubmittedTimeStamp() {
    return 0;
}
uint64_t Backend::GetRetiredTimeStamp() {
    return 0;
}
void Backend::SubmitUserTimeStamp(uint64_t) {}
uint64_t Backend::SampleTopGpuCycle() {
    return 0;
}
uint64_t Backend::SampleBottomGpuCycle() {
    return 0;
}
void Backend::WaitTimeStamp(uint64_t) {}
uint32_t Backend::GetGpuTimeout() {
    return 0;
}
void Backend::SetGpuTimeout(uint32_t) {}
uint32_t Backend::GetMiscParam(uint32_t, uint8_t*) {
    return 0;
}
void Backend::SetMiscParam(uint32_t, uint32_t, uint8_t*) {}
void Backend::SetInterruptCountLimit(uint32_t) {}
void Backend::SetSemaphore(uint32_t, uint8_t*) {}
void Backend::SetGpuFence(uint32_t, uint8_t*) {}
void Backend::InsertGpuTask(uint32_t, uint8_t*) {}
void Backend::BeginGpuTask(uint32_t, uint8_t*) {}
void Backend::EndGpuTask(uint32_t, uint8_t*) {}

} // namespace SplatPortEngine::Renderer::Backends
