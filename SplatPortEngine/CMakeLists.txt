cmake_minimum_required(VERSION 3.20)

project(SplatPortEngine
    VERSION 1.0.0
    DESCRIPTION "SplatPortEngine - Wii U static recompiler, Cafe OS runtime, and Vulkan GX2 renderer"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    message(STATUS "Build type not set - defaulting to Release.")
    set(CMAKE_BUILD_TYPE "Release" CACHE STRING "Choose the type of build." FORCE)
    set_property(CACHE CMAKE_BUILD_TYPE PROPERTY STRINGS "Debug" "Release" "RelWithDebInfo" "MinSizeRel")
endif()

option(SPLATPORT_BUILD_RECOMPILER "Build the SplatPortRecompiler CLI and libraries" ON)
option(SPLATPORT_BUILD_RENDERER "Build SplatPortRenderer and SplatPortCachePrepare" ON)
option(SPLATPORT_BUILD_RUNTIME "Build SplatPortRuntime and Splatoon" ON)
option(SPLATPORT_BUILD_MODS "Build first-party native mods against SplatPortModSdk" ON)
option(SPLATPORT_BUILD_TESTS "Build the SplatPortEngine test suite" OFF)
option(SPLATPORT_ENABLE_ASAN "Enable AddressSanitizer" OFF)
option(SPLATPORT_HYPER_OPTIMIZE "Zero-check guest memory and aggressive codegen flags" ON)
option(SPLATPORT_HOST_DEBUG_INFO "Emit debug symbols (-g) for non-Gambit host targets in Release builds" OFF)

set(SPLATPORT_RPX "" CACHE FILEPATH "Optional path to Gambit.rpx for manifest selection and game build")
set(SPLATPORT_MANIFEST "" CACHE FILEPATH "Optional explicit manifest path overriding auto-selection")
set(SPLATPORT_MANIFEST_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../Manifest" CACHE PATH "Directory containing *.manifest files")
set(SPLATPORT_GENERATED_DIR "${CMAKE_BINARY_DIR}/generated/Gambit" CACHE PATH "Directory containing generated Gambit C++")
set(SPLATPORT_TITLE_METADATA "" CACHE FILEPATH "Optional meta.xml override for console region profile")
set(SPLATPORT_APP_VERSION "" CACHE STRING "Client release version injected from release tag")
set(SPLATPORT_BUILD_VERSION "" CACHE STRING "Build version string displayed in the window title")

set(SPLATPORT_SELECTED_GAME_REVISION "")
if(EXISTS "${CMAKE_BINARY_DIR}/generated/Manifest/GameRevision.hpp")
    file(STRINGS "${CMAKE_BINARY_DIR}/generated/Manifest/GameRevision.hpp" _splatport_revision_lines
         REGEX "#define SPLATPORT_GAME_REVISION [0-9]+")
    if(_splatport_revision_lines)
        list(GET _splatport_revision_lines 0 _splatport_revision_line)
        string(REGEX REPLACE ".*#define SPLATPORT_GAME_REVISION ([0-9]+).*" "\\1"
               SPLATPORT_SELECTED_GAME_REVISION "${_splatport_revision_line}")
    endif()
endif()
if(NOT SPLATPORT_SELECTED_GAME_REVISION AND SPLATPORT_MANIFEST AND EXISTS "${SPLATPORT_MANIFEST}")
    file(STRINGS "${SPLATPORT_MANIFEST}" _splatport_app_version_lines REGEX "^[ ]*app_version[ ]*=")
    if(_splatport_app_version_lines)
        list(GET _splatport_app_version_lines 0 _splatport_app_version_line)
        string(REGEX REPLACE "^[ ]*app_version[ ]*=[ ]*([0-9]+).*$" "\\1"
               SPLATPORT_SELECTED_GAME_REVISION "${_splatport_app_version_line}")
    endif()
endif()
include(cmake/CompilerOptions.cmake)
include(cmake/Dependencies.cmake)

add_subdirectory(Common)
add_subdirectory(ModSdk)
add_subdirectory(External/LatteDecompiler)

if(SPLATPORT_BUILD_RECOMPILER)
    add_subdirectory(Recompiler)
endif()

if(SPLATPORT_BUILD_RENDERER OR SPLATPORT_BUILD_RUNTIME)
    add_subdirectory(Renderer)
endif()

if(SPLATPORT_BUILD_RENDERER)
    add_subdirectory(Tools/CachePrepare)
endif()

if(SPLATPORT_BUILD_RUNTIME)
    add_subdirectory(Runtime)
endif()

if(SPLATPORT_BUILD_MODS)
    add_subdirectory(Mods)
endif()

if(SPLATPORT_BUILD_TESTS)
    enable_testing()
    add_subdirectory(Tests)
endif()
