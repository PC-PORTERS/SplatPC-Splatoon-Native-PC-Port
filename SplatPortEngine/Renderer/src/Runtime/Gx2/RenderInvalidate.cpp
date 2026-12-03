#include "Gx2/RenderApi.hpp"
#include "Gx2/Perf.hpp"
#include "Backends/Backend.hpp"

namespace SplatPortEngine::Renderer::Gx2 {

void Invalidate(uint32_t Mode, uint32_t Addr, uint32_t Size) {
    PerfScope Scope(PerfSlot::Invalidate);
    Backends::Backend::Invalidate(Mode, Addr, Size, nullptr);
}

} // namespace SplatPortEngine::Renderer::Gx2
