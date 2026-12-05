#include "HostBridge.hpp"

namespace SplatPortEngine::Renderer {

namespace Detail {
HostCallbacks GlobalHostCallbacks{};
} // namespace Detail

void SetHostCallbacks(const HostCallbacks& Callbacks) {
    Detail::GlobalHostCallbacks = Callbacks;
}

const HostCallbacks& GetHostCallbacks() {
    return Detail::GlobalHostCallbacks;
}

} // namespace SplatPortEngine::Renderer
