cmake_minimum_required(VERSION 3.20)

file(GLOB_RECURSE ShaderFiles CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.glsl"
    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.vert"
    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.frag"
    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.comp"
)

set(GeneratedShaderDir "${CMAKE_CURRENT_BINARY_DIR}/generated")
set(GeneratedShaderHeader "${GeneratedShaderDir}/ShaderSources.hpp")

add_custom_command(
    OUTPUT "${GeneratedShaderHeader}"
    COMMAND "${CMAKE_COMMAND}"
        "-DSHADER_DIR=${CMAKE_CURRENT_SOURCE_DIR}/shaders"
        "-DOUT_DIR=${GeneratedShaderDir}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedShaders.cmake"
    DEPENDS ${ShaderFiles} "${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedShaders.cmake"
    COMMENT "Embedding AtmosphereMod GLSL shaders"
)

file(GLOB_RECURSE Sources CONFIGURE_DEPENDS "src/*.cpp")

add_library(SplatPortAtmosphereMod MODULE ${Sources} "${GeneratedShaderHeader}")

SplatPortSetCompilerOptions(SplatPortAtmosphereMod)

target_include_directories(SplatPortAtmosphereMod PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${GeneratedShaderDir}"
)

target_link_libraries(SplatPortAtmosphereMod PRIVATE
    SplatPortModSdk
    Vulkan::Headers
    volk::volk
    glslang::glslang
    glslang::glslang-default-resource-limits
    glslang::SPIRV
)

if(NOT WIN32)
    find_package(Threads REQUIRED)
    target_link_libraries(SplatPortAtmosphereMod PRIVATE Threads::Threads)
endif()

set_target_properties(SplatPortAtmosphereMod PROPERTIES
    PREFIX ""
    OUTPUT_NAME "AtmosphereMod"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/mods"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/mods"
)
