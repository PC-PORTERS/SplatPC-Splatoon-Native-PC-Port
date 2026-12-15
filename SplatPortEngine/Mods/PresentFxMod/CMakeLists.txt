cmake_minimum_required(VERSION 3.20)

file(GLOB_RECURSE Sources CONFIGURE_DEPENDS "src/*.cpp")

add_library(SplatPortPresentFxMod MODULE ${Sources})

SplatPortSetCompilerOptions(SplatPortPresentFxMod)

target_link_libraries(SplatPortPresentFxMod
    PRIVATE
        SplatPortModSdk
        SplatPortCommon
        volk::volk
)
target_include_directories(SplatPortPresentFxMod PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")

set_target_properties(SplatPortPresentFxMod PROPERTIES
    PREFIX ""
    OUTPUT_NAME "PresentFxMod"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/mods"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/mods"
)

add_custom_target(SplatPortPresentFxShaders ALL
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/shaders"
        "$<TARGET_FILE_DIR:SplatPortPresentFxMod>/PresentFxShaders"
)
add_dependencies(SplatPortPresentFxMod SplatPortPresentFxShaders)
