include(Catch)

add_library(SplatPortTestMod MODULE "${CMAKE_CURRENT_SOURCE_DIR}/Fixtures/TestMod.cpp")
SplatPortSetCompilerOptions(SplatPortTestMod)
target_link_libraries(SplatPortTestMod PRIVATE SplatPortModSdk)
set_target_properties(SplatPortTestMod PROPERTIES
    PREFIX ""
    OUTPUT_NAME "SplatPortTestMod"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
)

file(GLOB_RECURSE TestSources CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.c"
)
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

add_dependencies(SplatPortTests SplatPortTestMod)
catch_discover_tests(SplatPortTests)
