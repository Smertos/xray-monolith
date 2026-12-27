include_guard(GLOBAL)

function(xray_validate_resource_toolchain)
    if(NOT XRAY_BUILD_WINDOWS_DX11)
        return()
    endif()

    enable_language(RC)
endfunction()

function(xray_target_resources target)
    if(NOT XRAY_BUILD_WINDOWS_DX11)
        return()
    endif()

    foreach(resource_file IN LISTS ARGN)
        if(NOT EXISTS "${resource_file}")
            message(FATAL_ERROR "Resource file does not exist: ${resource_file}")
        endif()
        target_sources(${target} PRIVATE "${resource_file}")
    endforeach()
endfunction()
