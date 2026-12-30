include_guard(GLOBAL)

option(SPLATPORT_NATIVE_MARCH "Optimize Release builds for host CPU (-march=native)" ON)
option(SPLATPORT_ENABLE_AVX2 "Enable AVX2 code generation and runtime-dispatched AVX2 code paths" ON)
set(SPLATPORT_MSVC_JOBS "" CACHE STRING "Optional /MP process limit per MSVC target")

function(SplatPortSetCompilerOptions Target)
    set_target_properties(${Target} PROPERTIES
        CXX_STANDARD 20
        CXX_STANDARD_REQUIRED ON
        CXX_EXTENSIONS OFF
        POSITION_INDEPENDENT_CODE ON
    )

    if(MSVC)
        set(_splatport_mp_flag "/MP")
        if(DEFINED SPLATPORT_MSVC_JOBS AND NOT "${SPLATPORT_MSVC_JOBS}" STREQUAL "")
            if(SPLATPORT_MSVC_JOBS LESS 2)
                set(_splatport_mp_flag "")
            else()
                set(_splatport_mp_flag "/MP${SPLATPORT_MSVC_JOBS}")
            endif()
        endif()
        set(_splatport_warn_flag "/W4")
        if(Target STREQUAL "SplatPortGambit")
            set(_splatport_warn_flag "/W0")
        endif()
        target_compile_options(${Target} PRIVATE
            ${_splatport_warn_flag}
            /permissive-
            /Zc:__cplusplus
            /utf-8
            ${_splatport_mp_flag}
            $<$<CONFIG:Debug>:/Od>
            $<$<CONFIG:Debug>:/Zi>
            $<$<CONFIG:Release>:/O2>
            $<$<CONFIG:RelWithDebInfo>:/O2>
            $<$<CONFIG:RelWithDebInfo>:/Zi>
        )
        target_compile_definitions(${Target} PRIVATE
            _CRT_SECURE_NO_WARNINGS
            NOMINMAX
            WIN32_LEAN_AND_MEAN
        )
    else()
        target_compile_options(${Target} PRIVATE
            -Wall
            -Wextra
            -Wformat=2
            -Wno-unused-parameter
            -Wno-sign-compare
            $<$<CONFIG:Debug>:-g>
            $<$<CONFIG:Debug>:-O0>
            $<$<CONFIG:Debug>:-fno-omit-frame-pointer>
            $<$<CONFIG:Release>:-O3>
            $<$<CONFIG:Release>:-DNDEBUG>
            $<$<CONFIG:RelWithDebInfo>:-O2>
            $<$<CONFIG:RelWithDebInfo>:-g>
            $<$<CONFIG:RelWithDebInfo>:-DNDEBUG>
        )
        if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64)$")
            if(NOT SPLATPORT_ENABLE_AVX2)
                set(_SplatPortArchFlag "-march=x86-64")
            elseif(SPLATPORT_NATIVE_MARCH)
                set(_SplatPortArchFlag "-march=native")
            else()
                set(_SplatPortArchFlag "-march=x86-64-v3")
            endif()
            target_compile_options(${Target} PRIVATE
                $<$<CONFIG:Release>:${_SplatPortArchFlag}>
                $<$<CONFIG:RelWithDebInfo>:${_SplatPortArchFlag}>
            )
        endif()
        if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
            target_compile_options(${Target} PRIVATE -Wno-unused-private-field)
        elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
            target_compile_options(${Target} PRIVATE -Wno-maybe-uninitialized)
        endif()
    endif()

    set(_SplatPortCanAvx2Hash 0)
    if(SPLATPORT_ENABLE_AVX2
       AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64)$"
       AND CMAKE_CXX_COMPILER_ID MATCHES "^(GNU|Clang|AppleClang)$")
        set(_SplatPortCanAvx2Hash 1)
    endif()
    target_compile_definitions(${Target} PRIVATE SPLAT_CAN_AVX2_HASH=${_SplatPortCanAvx2Hash})

    if(SPLATPORT_HOST_DEBUG_INFO AND NOT Target STREQUAL "SplatPortGambit")
        if(MSVC)
            target_compile_options(${Target} PRIVATE $<$<CONFIG:Release>:/Zi>)
        else()
            target_compile_options(${Target} PRIVATE $<$<CONFIG:Release>:-g>)
        endif()
    endif()

    if(SPLATPORT_ENABLE_ASAN)
        if(MSVC)
            target_compile_options(${Target} PRIVATE /fsanitize=address)
        else()
            target_compile_options(${Target} PRIVATE -fsanitize=address -fno-omit-frame-pointer)
            target_link_options(${Target} PRIVATE -fsanitize=address)
        endif()
    endif()
endfunction()
