file(GLOB_RECURSE SPLATPORT_RECOMPILER_LIB_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
)
list(REMOVE_ITEM SPLATPORT_RECOMPILER_LIB_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/Cli/Main.cpp")

add_library(SplatPortRecompilerLib STATIC ${SPLATPORT_RECOMPILER_LIB_SOURCES})
SplatPortSetCompilerOptions(SplatPortRecompilerLib)
target_include_directories(SplatPortRecompilerLib
    PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
target_link_libraries(SplatPortRecompilerLib
    PUBLIC SplatPortCommon ZLIB::ZLIB nlohmann_json::nlohmann_json
)

add_executable(SplatPortRecompiler "${CMAKE_CURRENT_SOURCE_DIR}/src/Cli/Main.cpp")
SplatPortSetCompilerOptions(SplatPortRecompiler)
target_include_directories(SplatPortRecompiler PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(SplatPortRecompiler PRIVATE SplatPortRecompilerLib)
