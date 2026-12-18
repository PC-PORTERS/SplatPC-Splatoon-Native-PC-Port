#include "Backends/Vulkan/Backend.hpp"
#include "Backends/Vulkan/BackendDetail.hpp"
#include "Backends/Vulkan/Gx2/Gx2EngineApi.hpp"
#include "Backends/Vulkan/Overlay.hpp"
#include "Gx2/AsyncContext.hpp"

namespace SplatPortEngine::Renderer::Backends {

Renderer::Gx2::HostMemoryStats Backend::QueryHostMemoryStats() {
    return Backends::Gx2::QueryHostMemoryStats();
}

bool Backend::SetDisplayResolution(uint32_t Width, uint32_t Height) {
    return Backends::Gx2::SetDisplayResolution(Width, Height);
}

void Backend::InitRenderer() {
    Backends::Gx2::InitRenderer();
    InitDebugUi(Renderer::Gx2::GetAsyncWindow());
}

void Backend::FinishGpuWork() {
    Backends::Gx2::FinishGpuWork();
}

void Backend::ShutdownRenderer() {
    ShutdownDebugUi();
    Backends::Gx2::ShutdownRenderer();
}

void Backend::StartupWarmup(void (*Progress)(double)) {
    Backends::Gx2::StartupWarmup(Progress);
}

void Backend::StartSplashWarmup() {
    Backends::Gx2::StartSplashWarmup();
}

void Backend::WaitCacheWrites(uint32_t TimeoutMs) {
    Backends::Gx2::WaitCacheWrites(TimeoutMs);
}

void Backend::InitDebugUi(void* SdlWindow) {
    Detail::DebugUiWindow = SdlWindow;
}

void Backend::BeginDebugUiFrame() {}

void Backend::RenderDebugUi() {}

void Backend::ShutdownDebugUi() {
    Ui::ShutdownOverlay();
    Detail::DebugUiWindow = nullptr;
}

} // namespace SplatPortEngine::Renderer::Backends
