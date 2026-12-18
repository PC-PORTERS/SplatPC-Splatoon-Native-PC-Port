cmake_minimum_required(VERSION 3.20)

file(GLOB_RECURSE CACHE_PREPARE_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp")

add_executable(SplatPortCachePrepare ${CACHE_PREPARE_SOURCES})
SplatPortSetCompilerOptions(SplatPortCachePrepare)
target_include_directories(SplatPortCachePrepare PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(SplatPortCachePrepare
    PRIVATE
        SplatPortRendererCore
        SplatPortRendererBackend
        SplatPortCommon
        volk::volk_headers
)
if(MSVC)
    target_link_options(SplatPortCachePrepare PRIVATE /STACK:8388608)
elseif(WIN32)
    target_link_options(SplatPortCachePrepare PRIVATE -Wl,--stack,8388608)
endif()
