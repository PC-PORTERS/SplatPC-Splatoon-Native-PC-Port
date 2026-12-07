#include "Gx2/RenderHooks.hpp"

namespace SplatPortEngine::Renderer::Gx2 {

namespace RenderHooks {

void* AsyncWindow{nullptr};
CoreSlotHookFn CoreSlotHook{nullptr};
void (*FlushHook)(){nullptr};
bool (*FinishHook)(){nullptr};
void (*PollQueriesHook)(){nullptr};
void (*ServiceQueryWaiterHook)(){nullptr};

} // namespace RenderHooks

void SetAsyncWindow(void* Window) {
    RenderHooks::AsyncWindow = Window;
}

void* GetAsyncWindow() {
    return RenderHooks::AsyncWindow;
}

void SetCoreSlotHook(CoreSlotHookFn Hook) {
    RenderHooks::CoreSlotHook = Hook;
}

void SetRenderSyncHooks(void (*FlushFn)(), bool (*FinishFn)(), void (*PollQueriesFn)(),
                        void (*ServiceQueryWaiterFn)()) {
    RenderHooks::FlushHook = FlushFn;
    RenderHooks::FinishHook = FinishFn;
    RenderHooks::PollQueriesHook = PollQueriesFn;
    RenderHooks::ServiceQueryWaiterHook = ServiceQueryWaiterFn;
}

} // namespace SplatPortEngine::Renderer::Gx2
