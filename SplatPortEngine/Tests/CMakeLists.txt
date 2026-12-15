include(Catch)

add_library(SplatPortTestMod MODULE "${CMAKE_CURRENT_SOURCE_DIR}/Fixtures/TestMod.cpp")
SplatPortSetCompilerOptions(SplatPortTestMod)
target_link_libraries(SplatPortTestMod PRIVATE SplatPortModSdk)
set_target_properties(SplatPortTestMod PROPERTIES
    PREFIX ""
    OUTPUT_NAME "SplatPortTestMod"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
)

file(GLOB_RECURSE TestSources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp")
if(NOT SPLATPORT_SELECTED_GAME_REVISION STREQUAL "288")
    file(GLOB_RECURSE _splatpcserver_test_sources CONFIGURE_DEPENDS
         "${CMAKE_CURRENT_SOURCE_DIR}/src/SplatPcServer*Tests.cpp")
    list(REMOVE_ITEM TestSources ${_splatpcserver_test_sources})
endif()
add_executable(SplatPortTests ${TestSources})
SplatPortSetCompilerOptions(SplatPortTests)
target_include_directories(SplatPortTests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(SplatPortTests
    PRIVATE
        Catch2::Catch2WithMain
        SplatPortCommon
        SplatPortRecompilerLib
        SplatPortRendererCore
        SplatPortRuntime
)
target_compile_definitions(SplatPortTests PRIVATE
    SPLATPORT_TEST_MOD_PATH="$<TARGET_FILE:SplatPortTestMod>"
)

if(TARGET SplatPortPresentFxMod)
    target_compile_definitions(SplatPortTests PRIVATE
        SPLATPORT_PRESENT_FX_MOD_PATH="$<TARGET_FILE:SplatPortPresentFxMod>"
    )
    add_dependencies(SplatPortTests SplatPortPresentFxMod)
endif()

add_dependencies(SplatPortTests SplatPortTestMod)
if(TARGET SplatPortDiscordRpcMod)
    target_include_directories(SplatPortTests PRIVATE "${CMAKE_SOURCE_DIR}/Mods/DiscordRpcMod/include")
    target_compile_definitions(SplatPortTests PRIVATE
        SPLATPORT_DISCORD_RPC_MOD_PATH="$<TARGET_FILE:SplatPortDiscordRpcMod>"
    )
    add_dependencies(SplatPortTests SplatPortDiscordRpcMod)
endif()
catch_discover_tests(SplatPortTests)
