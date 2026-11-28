add_library(SplatPortModSdk INTERFACE)
target_include_directories(SplatPortModSdk
    INTERFACE
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/../Common/include"
)
