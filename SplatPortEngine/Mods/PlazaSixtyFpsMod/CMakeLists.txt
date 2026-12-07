file(GLOB_RECURSE Sources CONFIGURE_DEPENDS "src/*.cpp")

add_library(SplatPortPlazaSixtyFpsMod MODULE ${Sources})

target_link_libraries(SplatPortPlazaSixtyFpsMod
    PRIVATE
        SplatPortModSdk
)
target_include_directories(SplatPortPlazaSixtyFpsMod PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")

SplatPortSetCompilerOptions(SplatPortPlazaSixtyFpsMod)

set_target_properties(SplatPortPlazaSixtyFpsMod PROPERTIES
    PREFIX ""
    OUTPUT_NAME "PlazaSixtyFpsMod"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/mods"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/mods"
)
