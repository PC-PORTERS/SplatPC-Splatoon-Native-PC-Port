file(GLOB_RECURSE Sources CONFIGURE_DEPENDS "src/*.cpp")

add_library(SplatPortCinemaCameraMod MODULE ${Sources})
target_link_libraries(SplatPortCinemaCameraMod PRIVATE SplatPortModSdk)
target_include_directories(SplatPortCinemaCameraMod PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")

find_package(SDL3 CONFIG QUIET)
if(TARGET SDL3::SDL3)
    get_target_property(SplatSdlIncludeDirs SDL3::SDL3 INTERFACE_INCLUDE_DIRECTORIES)
elseif(TARGET SDL3::Headers)
    get_target_property(SplatSdlIncludeDirs SDL3::Headers INTERFACE_INCLUDE_DIRECTORIES)
elseif(SDL3_INCLUDE_DIRS)
    set(SplatSdlIncludeDirs ${SDL3_INCLUDE_DIRS})
endif()
if(SplatSdlIncludeDirs)
    target_include_directories(SplatPortCinemaCameraMod PRIVATE ${SplatSdlIncludeDirs})
endif()

SplatPortSetCompilerOptions(SplatPortCinemaCameraMod)

set_target_properties(SplatPortCinemaCameraMod PROPERTIES
    PREFIX ""
    OUTPUT_NAME "CinemaCameraMod"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/mods"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/mods"
)
