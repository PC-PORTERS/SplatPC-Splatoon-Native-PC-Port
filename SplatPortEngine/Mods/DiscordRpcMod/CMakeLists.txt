cmake_minimum_required(VERSION 3.20)

file(GLOB_RECURSE Sources CONFIGURE_DEPENDS "src/*.cpp")

add_library(SplatPortDiscordRpcMod MODULE ${Sources})

SplatPortSetCompilerOptions(SplatPortDiscordRpcMod)

target_link_libraries(SplatPortDiscordRpcMod PRIVATE SplatPortModSdk SplatPortCommon discord-rpc)
target_include_directories(SplatPortDiscordRpcMod PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")

if(NOT WIN32)
    find_package(Threads REQUIRED)
    target_link_libraries(SplatPortDiscordRpcMod PRIVATE Threads::Threads)
endif()

set_target_properties(SplatPortDiscordRpcMod PROPERTIES
    PREFIX ""
    OUTPUT_NAME "DiscordRpcMod"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/mods"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/mods"
)
