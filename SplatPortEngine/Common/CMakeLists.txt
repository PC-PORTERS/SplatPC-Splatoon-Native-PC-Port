file(GLOB_RECURSE Sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp")

add_library(SplatPortCommon STATIC ${Sources})
target_include_directories(SplatPortCommon
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
SplatPortSetCompilerOptions(SplatPortCommon)
