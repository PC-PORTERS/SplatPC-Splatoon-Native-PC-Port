#pragma once

#include "Gx2/AsyncContext.hpp"

namespace SplatPortEngine::Renderer::Gx2::RenderHooks {

extern void* AsyncWindow;
extern CoreSlotHookFn CoreSlotHook;
extern void (*FlushHook)();
extern bool (*FinishHook)();
extern void (*PollQueriesHook)();
extern void (*ServiceQueryWaiterHook)();

} // namespace SplatPortEngine::Renderer::Gx2::RenderHooks
