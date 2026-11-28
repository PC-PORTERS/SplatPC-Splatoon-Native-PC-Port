file(GLOB_RECURSE Sources CONFIGURE_DEPENDS "src/*.cpp")

add_library(SplatPortCinemaCameraMod MODULE ${Sources})
target_link_libraries(SplatPortCinemaCameraMod PRIVATE SplatPortModSdk)
target_include_directories(SplatPortCinemaCameraMod PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")

find_package(SDL2 CONFIG QUIET)
if(TARGET SDL2::SDL2-static)
    get_target_property(SplatSdlIncludeDirs SDL2::SDL2-static INTERFACE_INCLUDE_DIRECTORIES)
    if(SplatSdlIncludeDirs)
        target_include_directories(SplatPortCinemaCameraMod PRIVATE ${SplatSdlIncludeDirs})
    endif()
elseif(TARGET SDL2::SDL2)
    get_target_property(SplatSdlIncludeDirs SDL2::SDL2 INTERFACE_INCLUDE_DIRECTORIES)
    if(SplatSdlIncludeDirs)
        target_include_directories(SplatPortCinemaCameraMod PRIVATE ${SplatSdlIncludeDirs})
    endif()
elseif(SDL2_INCLUDE_DIRS)
    target_include_directories(SplatPortCinemaCameraMod PRIVATE ${SDL2_INCLUDE_DIRS})
endif()

SplatPortSetCompilerOptions(SplatPortCinemaCameraMod)

set_target_properties(SplatPortCinemaCameraMod PROPERTIES
    PREFIX ""
    OUTPUT_NAME "CinemaCameraMod"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/mods"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/mods"
)
