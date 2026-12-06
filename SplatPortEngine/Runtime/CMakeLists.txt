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
        ${SPLATPORT_SDL3_TARGET}
        SplatPortImGui
        Threads::Threads
)
if(NOT WIN32)
    target_link_libraries(SplatPortRuntime PRIVATE CURL::libcurl dl)
else()
    target_link_libraries(SplatPortRuntime PRIVATE ws2_32 winhttp crypt32 bcrypt)
endif()
set(_splatport_app_version "")
if(SPLATPORT_APP_VERSION MATCHES "([0-9]+(\\.[0-9]+)+)")
    set(_splatport_app_version "${CMAKE_MATCH_1}")
elseif(SPLATPORT_APP_VERSION)
    string(STRIP "${SPLATPORT_APP_VERSION}" _splatport_app_version)
endif()

target_compile_definitions(SplatPortRuntime
    PUBLIC
        SPLATPORT_HAVE_SDL3=1
        SPLATPORT_HAVE_MINIAUDIO=1
        SPLATPORT_HAVE_ZLIB=1
)

# Scope release/build-root metadata to OnlineBoot.cpp so a ReleaseTag change
# only recompiles OnlineBoot.cpp instead of all SplatPortRuntime objects.
set_property(SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/src/Online/OnlineBoot.cpp"
    APPEND PROPERTY COMPILE_DEFINITIONS
        SPLATPORT_DEFAULT_INTEGRITY_ROOT="${CMAKE_SOURCE_DIR}/.."
        SPLATPORT_APP_VERSION="${_splatport_app_version}"
)

if(EXISTS "${CMAKE_BINARY_DIR}/generated/Manifest/PltAutoRegister.cpp" AND
   (EXISTS "${SPLATPORT_GENERATED_DIR}/Gambit_data.c" OR EXISTS "${SPLATPORT_GENERATED_DIR}/Gambit_data.cpp"))
    if(EXISTS "${SPLATPORT_GENERATED_DIR}/Gambit_data.c")
        file(GLOB GambitGeneratedParts CONFIGURE_DEPENDS "${SPLATPORT_GENERATED_DIR}/Gambit_part*.c")
        set(GambitDataSource "${SPLATPORT_GENERATED_DIR}/Gambit_data.c")
        set(GambitRegisterSource "${SPLATPORT_GENERATED_DIR}/Gambit_register.c")
    else()
        file(GLOB GambitGeneratedParts CONFIGURE_DEPENDS "${SPLATPORT_GENERATED_DIR}/Gambit_part*.cpp")
        set(GambitDataSource "${SPLATPORT_GENERATED_DIR}/Gambit_data.cpp")
        set(GambitRegisterSource "${SPLATPORT_GENERATED_DIR}/Gambit_register.cpp")
    endif()
    add_library(SplatPortGambit STATIC
        ${GambitGeneratedParts}
        "${GambitDataSource}"
        "${GambitRegisterSource}"
        "${CMAKE_BINARY_DIR}/generated/Manifest/PltAutoRegister.cpp"
        "${CMAKE_BINARY_DIR}/generated/Manifest/PltStubs.cpp"
    )
    SplatPortSetCompilerOptions(SplatPortGambit)
    if(MSVC)
        target_compile_options(SplatPortGambit PRIVATE
            /bigobj
            /GS-
            /Gy-
            $<$<COMPILE_LANGUAGE:CXX>:/EHs-c->
            $<$<COMPILE_LANGUAGE:CXX>:/GR->
        )
        if(SPLATPORT_HYPER_OPTIMIZE)
            target_compile_definitions(SplatPortGambit PRIVATE SPLATPORT_HYPER_OPTIMIZE=1)
            target_compile_options(SplatPortGambit PRIVATE
                $<$<CONFIG:Release>:/Ob2>
                $<$<CONFIG:Release>:/Oi>
                $<$<CONFIG:Release>:/GT>
                $<$<NOT:$<CONFIG:Debug>>:/arch:AVX2>
            )
            if(SPLATPORT_GAME_LTO)
                target_compile_options(SplatPortGambit PRIVATE $<$<CONFIG:Release>:/GL>)
            endif()
        else()
            target_compile_options(SplatPortGambit PRIVATE $<$<CONFIG:Release>:/Ob1>)
        endif()
    else()
        target_compile_options(SplatPortGambit PRIVATE -fno-strict-aliasing -Wno-unused-label)
        if(SPLATPORT_HYPER_OPTIMIZE)
            target_compile_definitions(SplatPortGambit PRIVATE SPLATPORT_HYPER_OPTIMIZE=1)
        endif()
    endif()
    if(EXISTS "${SPLATPORT_GENERATED_DIR}/Gambit.h")
        set(_splatport_gambit_pch "${SPLATPORT_GENERATED_DIR}/Gambit.h")
        if(EXISTS "${SPLATPORT_GENERATED_DIR}/Gambit_inline.h")
            list(APPEND _splatport_gambit_pch "${SPLATPORT_GENERATED_DIR}/Gambit_inline.h")
        endif()
        set_source_files_properties(
            "${CMAKE_BINARY_DIR}/generated/Manifest/PltAutoRegister.cpp"
            "${CMAKE_BINARY_DIR}/generated/Manifest/PltStubs.cpp"
            PROPERTIES SKIP_PRECOMPILE_HEADERS ON
        )
        target_precompile_headers(SplatPortGambit PRIVATE ${_splatport_gambit_pch})
    endif()
    target_link_libraries(SplatPortGambit PUBLIC SplatPortRuntime)
    target_include_directories(SplatPortGambit PRIVATE "${SPLATPORT_GENERATED_DIR}")

    add_executable(Splatoon "${CMAKE_CURRENT_SOURCE_DIR}/src/Main.cpp")
    SplatPortSetCompilerOptions(Splatoon)
    target_link_libraries(Splatoon PRIVATE SplatPortGambit SplatPortRuntime)
    target_include_directories(Splatoon PRIVATE "${SPLATPORT_GENERATED_DIR}")
    if(MSVC)
        target_compile_options(Splatoon PRIVATE /Zc:tlsGuards-)
        target_link_options(Splatoon PRIVATE /STACK:8388608)
        if(SPLATPORT_HYPER_OPTIMIZE AND SPLATPORT_GAME_LTO)
            target_link_options(Splatoon PRIVATE $<$<CONFIG:Release>:/LTCG>)
        endif()
    endif()
endif()
