#include <SDL.h>

// Linker stubs for imgui_impl_sdl2.cpp when SDL2 is built in Vulkan-only profile.
extern "C" {

void SDL_GL_GetDrawableSize(SDL_Window* Window, int* Width, int* Height) {
    if (Width) *Width = 0;
    if (Height) *Height = 0;
    SDL_GetWindowSize(Window, Width, Height);
}

SDL_GLContext SDL_GL_GetCurrentContext(void) {
    return nullptr;
}

int SDL_GL_SetAttribute(SDL_GLattr, int) {
    return SDL_SetError("SDL2 built without OpenGL support");
}

SDL_GLContext SDL_GL_CreateContext(SDL_Window*) {
    SDL_SetError("SDL2 built without OpenGL support");
    return nullptr;
}

int SDL_GL_MakeCurrent(SDL_Window*, SDL_GLContext) {
    return SDL_SetError("SDL2 built without OpenGL support");
}

void SDL_GL_DeleteContext(SDL_GLContext) {}

int SDL_GL_SetSwapInterval(int) {
    return SDL_SetError("SDL2 built without OpenGL support");
}

void SDL_GL_SwapWindow(SDL_Window*) {}

} // extern "C"
