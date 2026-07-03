include_guard(GLOBAL)

function(xray_create_build_settings_target)
    if(TARGET xray_build_settings)
        return()
    endif()

    add_library(xray_build_settings INTERFACE)
    xray_target_compiler_defaults(xray_build_settings)
    xray_target_windows_defaults(xray_build_settings)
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

    if(XRAY_BUILD_WINDOWS_DX11)
        target_compile_definitions(${target} PRIVATE ${export_define})

        if(ARGC GREATER 2 AND ARGV2)
            target_compile_definitions(${target} PRIVATE _USRDLL)
        endif()

        if(XRAY_ENABLE_PROFILER)
            target_compile_definitions(${target} PRIVATE XRCORE_PROFILER)
        endif()
    endif()
endfunction()

function(xray_output_name_for_variant out_var)
    if(XRAY_BUILD_VARIANT STREQUAL "dx11")
        set(_name AnomalyDX11)
    elseif(XRAY_BUILD_VARIANT STREQUAL "dx11-avx")
        set(_name AnomalyDX11AVX)
    elseif(XRAY_BUILD_VARIANT STREQUAL "profiled-dx11")
        set(_name AnomalyDX11)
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
    if(create_source)
        set_source_files_properties("${create_source}" PROPERTIES SKIP_PRECOMPILE_HEADERS OFF)
    endif()
endfunction()
