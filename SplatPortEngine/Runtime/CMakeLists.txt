file(GLOB_RECURSE RuntimeSources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp")
list(REMOVE_ITEM RuntimeSources "${CMAKE_CURRENT_SOURCE_DIR}/src/Main.cpp")

add_library(SplatPortRuntime STATIC ${RuntimeSources})
SplatPortSetCompilerOptions(SplatPortRuntime)
target_include_directories(SplatPortRuntime
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
        "${CMAKE_BINARY_DIR}/generated/Manifest"
        "${CMAKE_BINARY_DIR}/generated/Manifest/Addresses"
    PRIVATE
        "${CMAKE_BINARY_DIR}/generated/Gambit"
)
target_link_libraries(SplatPortRuntime
    PUBLIC
        SplatPortCommon
        SplatPortModSdk
        SplatPortRenderer
    PRIVATE
        SplatPortMiniaudio
        ZLIB::ZLIB
        nlohmann_json::nlohmann_json
        ${SPLATPORT_SDL2_TARGET}
        SplatPortImGui
        Threads::Threads
)
if(NOT WIN32)
    target_link_libraries(SplatPortRuntime PRIVATE CURL::libcurl dl)
else()
    target_link_libraries(SplatPortRuntime PRIVATE ws2_32 winhttp crypt32)
endif()
target_compile_definitions(SplatPortRuntime
    PUBLIC
        SPLATPORT_HAVE_SDL2=1
        SPLATPORT_HAVE_MINIAUDIO=1
        SPLATPORT_HAVE_ZLIB=1
)

if(EXISTS "${CMAKE_BINARY_DIR}/generated/Manifest/PltAutoRegister.cpp" AND
   EXISTS "${SPLATPORT_GENERATED_DIR}/Gambit_data.cpp")
    file(GLOB GambitGeneratedSources CONFIGURE_DEPENDS "${SPLATPORT_GENERATED_DIR}/*.cpp")
    add_library(SplatPortGambit STATIC
        ${GambitGeneratedSources}
        "${CMAKE_BINARY_DIR}/generated/Manifest/PltAutoRegister.cpp"
        "${CMAKE_BINARY_DIR}/generated/Manifest/PltStubs.cpp"
    )
    SplatPortSetCompilerOptions(SplatPortGambit)
    if(NOT MSVC)
        target_compile_options(SplatPortGambit PRIVATE -Wno-unused-label)
    endif()
    target_link_libraries(SplatPortGambit PUBLIC SplatPortRuntime)
    target_include_directories(SplatPortGambit PRIVATE "${SPLATPORT_GENERATED_DIR}")

    add_executable(Splatoon "${CMAKE_CURRENT_SOURCE_DIR}/src/Main.cpp")
    SplatPortSetCompilerOptions(Splatoon)
    target_link_libraries(Splatoon PRIVATE SplatPortGambit SplatPortRuntime)
    target_include_directories(Splatoon PRIVATE "${SPLATPORT_GENERATED_DIR}")
endif()
