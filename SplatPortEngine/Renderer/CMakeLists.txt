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
        volk::volk_headers
    PRIVATE
        glslang::glslang
        glslang::glslang-default-resource-limits
        glslang::SPIRV
)

if(SPLATPORT_BUILD_RENDERER OR SPLATPORT_BUILD_RUNTIME)
    file(GLOB_RECURSE RENDERER_RUNTIME_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/Runtime/*.cpp")
    add_library(SplatPortRenderer STATIC ${RENDERER_RUNTIME_SOURCES})
    SplatPortSetCompilerOptions(SplatPortRenderer)
    target_include_directories(SplatPortRenderer
        PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include"
    )
    target_link_libraries(SplatPortRenderer
        PUBLIC
            SplatPortRendererCore
            SplatPortCommon
            SplatPortModSdk
            SplatPortImGui
            ${SPLATPORT_SDL2_TARGET}
            volk::volk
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
