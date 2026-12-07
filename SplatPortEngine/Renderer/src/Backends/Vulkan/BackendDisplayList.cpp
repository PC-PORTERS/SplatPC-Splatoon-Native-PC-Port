#include "Backends/Vulkan/Backend.hpp"
#include "Backends/Vulkan/Gx2/Gx2EngineApi.hpp"

namespace SplatPortEngine::Renderer::Backends {

bool Backend::BeginDisplayListEx(uint32_t, uint32_t, uint8_t*) {
    return false;
}
bool Backend::EndDisplayList(uint32_t, uint32_t, uint8_t*) {
    return false;
}
void Backend::CallDisplayList(uint32_t, uint32_t, uint8_t*) {}
void Backend::DirectCallDisplayList(uint32_t, uint32_t, uint8_t*) {}
void Backend::CopyDisplayList(uint32_t, uint32_t, uint8_t*) {}
void Backend::PatchDisplayList(uint32_t, uint32_t, uint8_t*) {}
uint32_t Backend::GetCurrentDisplayList(uint8_t*) {
    return 0;
}
uint32_t Backend::GetDisplayListWriteStatus() {
    return 0;
}
bool Backend::RBeginDisplayListEx(uint32_t, uint32_t, uint8_t*) {
    return false;
}
bool Backend::REndDisplayList(uint32_t, uint32_t, uint8_t*) {
    return false;
}
void Backend::RCallDisplayList(uint32_t, uint32_t, uint8_t*) {}
void Backend::RDirectCallDisplayList(uint32_t, uint32_t, uint8_t*) {}

} // namespace SplatPortEngine::Renderer::Backends
