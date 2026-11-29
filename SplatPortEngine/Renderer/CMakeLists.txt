set(SPLATPORT_RENDERER_BACKEND "Vulkan" CACHE STRING "GX2 converter backend (compile-time selection, no runtime switch)")
set_property(CACHE SPLATPORT_RENDERER_BACKEND PROPERTY STRINGS Vulkan Null)
if(NOT SPLATPORT_RENDERER_BACKEND STREQUAL "Vulkan" AND NOT SPLATPORT_RENDERER_BACKEND STREQUAL "Null")
    message(FATAL_ERROR "SPLATPORT_RENDERER_BACKEND must be Vulkan or Null")
endif()

file(GLOB_RECURSE RENDERER_CORE_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/Core/*.cpp")
add_library(SplatPortRendererCore STATIC ${RENDERER_CORE_SOURCES})
SplatPortSetCompilerOptions(SplatPortRendererCore)
target_include_directories(SplatPortRendererCore
    PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
target_link_libraries(SplatPortRendererCore
    PUBLIC
        SplatPortCommon
        SplatPortModSdk
        SplatPortLatteDecompiler
)

if(SPLATPORT_RENDERER_BACKEND STREQUAL "Null")
    file(GLOB_RECURSE RENDERER_BACKEND_SOURCES CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/src/Backends/Null-Backend/*.cpp")
    add_library(SplatPortRendererBackend STATIC ${RENDERER_BACKEND_SOURCES})
    SplatPortSetCompilerOptions(SplatPortRendererBackend)
    target_include_directories(SplatPortRendererBackend
        PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include"
    )
    target_link_libraries(SplatPortRendererBackend
        PUBLIC
            SplatPortRendererCore
            SplatPortCommon
        PRIVATE
            volk::volk_headers
    )
else()
    file(GLOB_RECURSE RENDERER_BACKEND_SOURCES CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/src/Backends/Vulkan/*.cpp")
    add_library(SplatPortRendererBackend STATIC ${RENDERER_BACKEND_SOURCES})
    SplatPortSetCompilerOptions(SplatPortRendererBackend)
    target_include_directories(SplatPortRendererBackend
        PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include"
    )
    target_link_libraries(SplatPortRendererBackend
        PUBLIC
            SplatPortRendererCore
            SplatPortCommon
            SplatPortModSdk
            SplatPortImGui
            ${SPLATPORT_SDL3_TARGET}
            volk::volk
        PRIVATE
            glslang::glslang
            glslang::glslang-default-resource-limits
            glslang::SPIRV
    )
endif()

if(SPLATPORT_BUILD_RENDERER OR SPLATPORT_BUILD_RUNTIME)
    file(GLOB_RECURSE RENDERER_RUNTIME_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/Runtime/*.cpp")
    add_library(SplatPortRenderer STATIC ${RENDERER_RUNTIME_SOURCES})
    SplatPortSetCompilerOptions(SplatPortRenderer)
    if(SPLATPORT_RENDERER_BACKEND STREQUAL "Null")
        target_compile_definitions(SplatPortRenderer PRIVATE SPLATPORT_BACKEND_NULL=1)
    else()
        target_compile_definitions(SplatPortRenderer PRIVATE SPLATPORT_BACKEND_VULKAN=1)
    endif()
    target_include_directories(SplatPortRenderer
        PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include"
    )
    target_link_libraries(SplatPortRenderer
        PUBLIC
            SplatPortRendererCore
            SplatPortRendererBackend
            SplatPortCommon
            SplatPortModSdk
            SplatPortImGui
            ${SPLATPORT_SDL3_TARGET}
    )
endif()

file(GLOB_RECURSE RENDERER_HEADLESS_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/Headless/*.cpp")
add_library(SplatPortRendererHeadless STATIC ${RENDERER_HEADLESS_SOURCES})
SplatPortSetCompilerOptions(SplatPortRendererHeadless)
target_include_directories(SplatPortRendererHeadless
    PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
target_link_libraries(SplatPortRendererHeadless
    PUBLIC
        SplatPortRendererCore
        SplatPortCommon
)
