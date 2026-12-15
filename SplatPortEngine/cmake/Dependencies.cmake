include_guard(GLOBAL)
include(FetchContent)

find_package(ZLIB REQUIRED)

# nlohmann/json: prefer system package, fallback to FetchContent (no vendoring in source tree).
find_package(nlohmann_json QUIET)
if(NOT TARGET nlohmann_json::nlohmann_json)
    FetchContent_Declare(
        nlohmann_json
        URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.hpp
        URL_HASH SHA256=9bea4c8066ef4a1c206b2be5a36302f8926f7fdc6087af5d20b417d0cf103ea6
        DOWNLOAD_NO_EXTRACT TRUE
        DOWNLOAD_DIR "${CMAKE_BINARY_DIR}/_deps/nlohmann_include/nlohmann"
    )
    FetchContent_MakeAvailable(nlohmann_json)
    add_library(nlohmann_json INTERFACE)
    add_library(nlohmann_json::nlohmann_json ALIAS nlohmann_json)
    target_include_directories(nlohmann_json INTERFACE "${CMAKE_BINARY_DIR}/_deps/nlohmann_include")
endif()

if(SPLATPORT_BUILD_RENDERER OR SPLATPORT_BUILD_RUNTIME OR SPLATPORT_BUILD_MODS)
    find_package(VulkanHeaders CONFIG REQUIRED)
    find_package(volk CONFIG REQUIRED)
    find_package(glslang CONFIG REQUIRED)
endif()

if(SPLATPORT_BUILD_MODS)
    set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(DRPC_CLANG_FORMAT OFF CACHE BOOL "" FORCE)
    set(ENABLE_IO_THREAD ON CACHE BOOL "" FORCE)
    FetchContent_Declare(
        discord-rpc
        GIT_REPOSITORY https://github.com/eden-emulator/discord-rpc.git
        GIT_TAG 2f5ef314a894023af39e7525010daad4d8fb5795
        GIT_SHALLOW TRUE
        PATCH_COMMAND git checkout -- include/discord_rpc.h src/serialization.cpp COMMAND git apply "${CMAKE_CURRENT_LIST_DIR}/discord-rpc-buttons.patch"
    )
    FetchContent_MakeAvailable(discord-rpc)
    set_target_properties(discord-rpc PROPERTIES POSITION_INDEPENDENT_CODE ON)
    target_include_directories(discord-rpc PUBLIC $<BUILD_INTERFACE:${discord-rpc_SOURCE_DIR}/include>)
endif()

if(SPLATPORT_BUILD_RENDERER OR SPLATPORT_BUILD_RUNTIME)
    find_package(SDL3 CONFIG REQUIRED)
    if(TARGET SDL3::SDL3-static)
        set(SPLATPORT_SDL3_TARGET SDL3::SDL3-static)
    elseif(TARGET SDL3::SDL3)
        set(SPLATPORT_SDL3_TARGET SDL3::SDL3)
    else()
        message(FATAL_ERROR "SDL3 target not found")
    endif()

    # Dear ImGui (docking branch) fetched into build tree.
    FetchContent_Declare(
        imgui
        GIT_REPOSITORY https://github.com/ocornut/imgui.git
        GIT_TAG docking
        GIT_SHALLOW TRUE
    )
    FetchContent_GetProperties(imgui)
    if(NOT imgui_POPULATED)
        FetchContent_Populate(imgui)
    endif()

    set(SPLATPORT_IMGUI_SOURCES
        "${imgui_SOURCE_DIR}/imgui.cpp"
        "${imgui_SOURCE_DIR}/imgui_draw.cpp"
        "${imgui_SOURCE_DIR}/imgui_tables.cpp"
        "${imgui_SOURCE_DIR}/imgui_widgets.cpp"
        "${imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp"
        "${imgui_SOURCE_DIR}/backends/imgui_impl_vulkan.cpp"
    )
    # Only build the GL stubs when SDL3 itself lacks the SDL_GL_* symbols.
    include(CheckCXXSourceCompiles)
    include(CMakePushCheckState)
    cmake_push_check_state(RESET)
    get_target_property(_splatport_sdl3_inc ${SPLATPORT_SDL3_TARGET} INTERFACE_INCLUDE_DIRECTORIES)
    if(_splatport_sdl3_inc)
        set(CMAKE_REQUIRED_INCLUDES ${_splatport_sdl3_inc})
    endif()
    set(CMAKE_REQUIRED_LIBRARIES ${SPLATPORT_SDL3_TARGET})
    check_cxx_source_compiles("
#include <stddef.h>
#include <SDL3/SDL.h>
int main(void) { return (int)(size_t)&SDL_GL_CreateContext; }
" SPLATPORT_SDL3_HAS_GL_SYMBOLS)
    cmake_pop_check_state()
    if(NOT SPLATPORT_SDL3_HAS_GL_SYMBOLS)
        list(APPEND SPLATPORT_IMGUI_SOURCES "${CMAKE_CURRENT_LIST_DIR}/ImGuiSdlGlStubs.cpp")
    endif()

    add_library(SplatPortImGui STATIC ${SPLATPORT_IMGUI_SOURCES})
    target_include_directories(SplatPortImGui PUBLIC "${imgui_SOURCE_DIR}" "${imgui_SOURCE_DIR}/backends")
    target_compile_definitions(SplatPortImGui PRIVATE IMGUI_IMPL_VULKAN_NO_PROTOTYPES)
    target_link_libraries(SplatPortImGui PUBLIC ${SPLATPORT_SDL3_TARGET} Vulkan::Headers volk::volk)
endif()

if(SPLATPORT_BUILD_RUNTIME)
    find_package(Threads REQUIRED)
    if(NOT WIN32)
        find_package(CURL REQUIRED)
    endif()

    # miniaudio: header-only audio backend fetched into build tree.
    FetchContent_Declare(
        miniaudio
        GIT_REPOSITORY https://github.com/mackron/miniaudio.git
        GIT_TAG 0.11.25
        GIT_SHALLOW TRUE
        SOURCE_SUBDIR "__none__"
    )
    FetchContent_MakeAvailable(miniaudio)
    add_library(SplatPortMiniaudio INTERFACE)
    target_include_directories(SplatPortMiniaudio INTERFACE "${miniaudio_SOURCE_DIR}")
endif()

if(SPLATPORT_BUILD_TESTS)
    FetchContent_Declare(
        Catch2
        GIT_REPOSITORY https://github.com/catchorg/Catch2.git
        GIT_TAG v3.7.1
        GIT_SHALLOW TRUE
    )
    FetchContent_MakeAvailable(Catch2)
endif()
