include_guard(GLOBAL)

function(xray_create_build_settings_target)
    if(TARGET xray_build_settings)
        return()
    endif()

    add_library(xray_build_settings INTERFACE)
    xray_target_compiler_defaults(xray_build_settings)
    xray_target_windows_defaults(xray_build_settings)
    if(XRAY_PORTABLE)
        # The frame history of xrProfiler exists, see xrCore/profiler.h.
        target_compile_definitions(xray_build_settings INTERFACE XRAY_FRAME_HISTORY)
    endif()
    if(XRAY_ENABLE_TRACY)
        # xrCore/profiler.h measures in all targets or in none.
        target_compile_definitions(xray_build_settings INTERFACE XRAY_TRACY)
    endif()
endfunction()

function(xray_apply_target_defaults target)
    if(NOT TARGET ${target})
        message(FATAL_ERROR "xray_apply_target_defaults target does not exist: ${target}")
    endif()

    target_link_libraries(${target} PRIVATE xray_build_settings)
endfunction()

function(xray_target_windows_library_definitions target export_define)
    if(NOT TARGET ${target})
        message(FATAL_ERROR "xray_target_windows_library_definitions target does not exist: ${target}")
    endif()

    # The export define also selects the library's internal header paths and
    # implementation declarations. It is required while compiling the target
    # even when the native build produces a static library.
    target_compile_definitions(${target} PRIVATE ${export_define})

    if(XRAY_BUILD_WINDOWS_DX11)
        if(ARGC GREATER 2 AND ARGV2)
            target_compile_definitions(${target} PRIVATE _USRDLL)
        endif()
    endif()

    if(XRAY_ENABLE_PROFILER)
        target_compile_definitions(${target} PRIVATE XRCORE_PROFILER)
    endif()
endfunction()

function(xray_output_name_for_variant out_var)
    if(XRAY_BUILD_VARIANT STREQUAL "dx11")
        set(_name AnomalyDX11)
    elseif(XRAY_BUILD_VARIANT STREQUAL "dx11-avx")
        set(_name AnomalyDX11AVX)
    elseif(XRAY_BUILD_VARIANT STREQUAL "profiled-dx11")
        set(_name ProfiledDX11)
    elseif(XRAY_BUILD_VARIANT STREQUAL "r5-vulkan")
        set(_name AnomalyR5)
    else()
        set(_name "${PROJECT_NAME}")
    endif()

    set(${out_var} "${_name}" PARENT_SCOPE)
endfunction()

function(xray_set_output_name_for_variant target)
    if(NOT TARGET ${target})
        message(FATAL_ERROR "xray_set_output_name_for_variant target does not exist: ${target}")
    endif()

    xray_output_name_for_variant(_xray_output_name)
    set_target_properties(${target} PROPERTIES OUTPUT_NAME "${_xray_output_name}")
endfunction()

function(xray_stage_runtime_dlls target)
    if(NOT TARGET ${target})
        message(FATAL_ERROR "xray_stage_runtime_dlls target does not exist: ${target}")
    endif()

    if(NOT XRAY_BUILD_WINDOWS_DX11 OR NOT XRAY_STAGE_RUNTIME_DLLS)
        return()
    endif()

    set(_runtime_dlls)

    foreach(_dll IN LISTS XRAY_SDK_RUNTIME_DLLS)
        if(EXISTS "${XRAY_SDK_DIR}/binaries/${_dll}")
            list(APPEND _runtime_dlls "${XRAY_SDK_DIR}/binaries/${_dll}")
            if(_dll STREQUAL "discord_game_sdk.dll")
                message(STATUS "Staging discord_game_sdk.dll; checked-in Discord SDK is an import library plus DLL, not a static linkable SDK.")
            endif()
        else()
            message(WARNING "SDK runtime DLL will not be staged because it was not found: ${XRAY_SDK_DIR}/binaries/${_dll}")
        endif()
    endforeach()

    if(XRAY_SDL3_DLL AND EXISTS "${XRAY_SDL3_DLL}")
        list(APPEND _runtime_dlls "${XRAY_SDL3_DLL}")
    endif()

    if(_runtime_dlls)
        add_custom_command(
            TARGET ${target}
            POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${_runtime_dlls} "$<TARGET_FILE_DIR:${target}>"
            COMMENT "Staging runtime DLLs beside $<TARGET_FILE_NAME:${target}>"
            VERBATIM
        )

        if(NOT TARGET xray_stage_runtime_dlls)
            add_custom_target(
                xray_stage_runtime_dlls
                COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${_runtime_dlls} "$<TARGET_FILE_DIR:${target}>"
                COMMENT "Staging runtime DLLs beside $<TARGET_FILE_NAME:${target}>"
                VERBATIM
            )
            add_dependencies(xray_stage_runtime_dlls ${target})
        endif()
    endif()
endfunction()

function(xray_target_pch target header create_source)
    if(NOT TARGET ${target})
        message(FATAL_ERROR "xray_target_pch target does not exist: ${target}")
    endif()

    if(XRAY_DISABLE_PCH)
        return()
    endif()

    if(CMAKE_VERSION VERSION_LESS 3.16)
        message(FATAL_ERROR "xray_target_pch requires CMake 3.16 or newer.")
    endif()

    target_precompile_headers(${target} PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:${header}>")
    if(XRAY_COMPILER_FAMILY STREQUAL "clang")
        # A timestamp in the header would make each rebuild miss in ccache.
        target_compile_options(${target} PRIVATE
            "$<$<COMPILE_LANGUAGE:CXX>:SHELL:-Xclang -fno-pch-timestamp>")
    endif()
    if(create_source)
        set_source_files_properties("${create_source}" PROPERTIES SKIP_PRECOMPILE_HEADERS OFF)
    endif()
endfunction()

# Precompiles xrCore.h once for all targets that call xray_target_core_pch().
function(xray_create_core_pch_target)
    if(NOT XRAY_UNITY_BUILD OR XRAY_DISABLE_PCH OR NOT XRAY_COMPILER_FAMILY STREQUAL "clang")
        return()
    endif()

    set(_source "${CMAKE_CURRENT_BINARY_DIR}/xrCorePch.cpp")
    file(CONFIGURE OUTPUT "${_source}" CONTENT "")
    add_library(xrCorePch OBJECT "${_source}")
    xray_apply_target_defaults(xrCorePch)
    target_include_directories(xrCorePch PRIVATE "${XRAY_SOURCE_DIR}/xrCore")
    xray_target_pch(xrCorePch "${XRAY_SOURCE_DIR}/xrCore/xrCore.h" "")
endfunction()

# xray_target_core_pch(<target>)
# Only for targets with the default C++ standard. Clang reports an error if a
# target defines a macro differently than the precompiled header. A macro that
# only the target defines must not matter to xrCore.h.
function(xray_target_core_pch target)
    if(NOT TARGET xrCorePch)
        return()
    endif()

    set_property(TARGET ${target} PROPERTY PRECOMPILE_HEADERS)
    set_target_properties(${target} PROPERTIES DISABLE_PRECOMPILE_HEADERS OFF)
    target_precompile_headers(${target} REUSE_FROM xrCorePch)
endfunction()

# xray_target_unity(<target> <batch size> [PREFIX_HEADER <header>] [SKIP <source>...])
# PREFIX_HEADER includes the header directly instead of precompiling it, which
# is faster when the target has only one or two unity files. A skipped source
# keeps its own translation unit, because its file-scope names or macros clash
# with other sources.
function(xray_target_unity target batch_size)
    cmake_parse_arguments(_unity "" "PREFIX_HEADER" "SKIP" ${ARGN})
    if(_unity_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "xray_target_unity received unknown arguments: ${_unity_UNPARSED_ARGUMENTS}")
    endif()
    if(NOT TARGET ${target})
        message(FATAL_ERROR "xray_target_unity target does not exist: ${target}")
    endif()
    if(NOT XRAY_UNITY_BUILD)
        return()
    endif()

    set_target_properties(${target} PROPERTIES
        UNITY_BUILD ON
        UNITY_BUILD_BATCH_SIZE ${batch_size}
    )
    if(_unity_PREFIX_HEADER)
        set_target_properties(${target} PROPERTIES DISABLE_PRECOMPILE_HEADERS ON)
        target_compile_options(${target} PRIVATE
            "$<$<COMPILE_LANGUAGE:CXX>:SHELL:$<IF:$<CXX_COMPILER_ID:MSVC>,/FI,-include> \"${_unity_PREFIX_HEADER}\">")
    endif()
    if(_unity_SKIP)
        set_source_files_properties(${_unity_SKIP} PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
    endif()
endfunction()

# xray_add_test_group(<target> [OBJECT_LIBRARY <target>] [DRIVER_INCLUDE <header>]
#     TESTS <test name> <source> [<test name> <source>...])
# Links tests that need the same headers and libraries into one executable. Each
# source defines int <file name>(int, char**), and the first argument of the
# executable selects it. So each test still has a process of its own. A unity
# build combines the sources, so each keeps its names in its own namespace.
# OBJECT_LIBRARY compiles the sources in a separate target.
function(xray_add_test_group target)
    cmake_parse_arguments(_group "" "OBJECT_LIBRARY;DRIVER_INCLUDE" "TESTS" ${ARGN})
    if(_group_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "xray_add_test_group received unknown arguments: ${_group_UNPARSED_ARGUMENTS}")
    endif()

    set(_names)
    set(_sources)
    set(_functions)
    while(_group_TESTS)
        list(POP_FRONT _group_TESTS _name _source)
        cmake_path(GET _source STEM _function)
        list(APPEND _names ${_name})
        list(APPEND _sources ${_source})
        list(APPEND _functions ${_function})
    endwhile()

    set(_driver_options)
    if(_group_DRIVER_INCLUDE)
        set(_driver_options EXTRA_INCLUDE "${_group_DRIVER_INCLUDE}")
    endif()
    create_test_sourcelist(_driver_and_tests ${target}_main.cpp ${_functions} ${_driver_options})
    list(GET _driver_and_tests 0 _driver)

    if(_group_OBJECT_LIBRARY)
        add_library(${_group_OBJECT_LIBRARY} OBJECT ${_driver} ${_sources})
        xray_target_unity(${_group_OBJECT_LIBRARY} 0)
        add_executable(${target} $<TARGET_OBJECTS:${_group_OBJECT_LIBRARY}>)
    else()
        add_executable(${target} ${_driver} ${_sources})
        xray_target_unity(${target} 0)
    endif()
    set_target_properties(${target} PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
    )

    foreach(_name _function IN ZIP_LISTS _names _functions)
        add_test(NAME ${_name} COMMAND ${target} ${_function}
            WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
    endforeach()
endfunction()
