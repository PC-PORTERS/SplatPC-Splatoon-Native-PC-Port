#include <SDL3/SDL.h>

// Linker stubs for imgui_impl_sdl3.cpp when SDL3 is built in Vulkan-only profile.
extern "C" {

SDL_GLContext SDL_GL_GetCurrentContext(void) {
    return nullptr;
}

bool SDL_GL_SetAttribute(SDL_GLAttr, int) {
    return SDL_SetError("SDL3 built without OpenGL support");
}

SDL_GLContext SDL_GL_CreateContext(SDL_Window*) {
    SDL_SetError("SDL3 built without OpenGL support");
    return nullptr;
}

bool SDL_GL_MakeCurrent(SDL_Window*, SDL_GLContext) {
    return SDL_SetError("SDL3 built without OpenGL support");
}

bool SDL_GL_DestroyContext(SDL_GLContext) {
    return true;
}

bool SDL_GL_SetSwapInterval(int) {
    return SDL_SetError("SDL3 built without OpenGL support");
}

bool SDL_GL_SwapWindow(SDL_Window*) {
    return true;
}

} // extern "C"
