file(GLOB_RECURSE Sources CONFIGURE_DEPENDS "src/*.cpp")

add_library(SplatPortIdleLookAroundMod MODULE ${Sources})

target_link_libraries(SplatPortIdleLookAroundMod
    PRIVATE
        SplatPortModSdk
)
target_include_directories(SplatPortIdleLookAroundMod PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")

SplatPortSetCompilerOptions(SplatPortIdleLookAroundMod)

set_target_properties(SplatPortIdleLookAroundMod PROPERTIES
    PREFIX ""
    OUTPUT_NAME "IdleLookAroundMod"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/mods"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/mods"
)
