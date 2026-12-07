#pragma once

#if defined(SPLATPORT_HAVE_SDL3) || defined(HAVE_SDL3)
#include <SDL3/SDL.h>
#endif

namespace SplatPortEngine::Runtime::GameManager::Detail {

#if defined(SPLATPORT_HAVE_SDL3) || defined(HAVE_SDL3)
bool InitSdlWithVulkanVideoFallback();
SDL_Window* CreateVulkanPlatformWindow(const char* Title, bool Fullscreen);
#endif

} // namespace SplatPortEngine::Runtime::GameManager::Detail
