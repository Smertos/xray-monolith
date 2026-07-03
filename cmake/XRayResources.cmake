include_guard(GLOBAL)

function(xray_validate_resource_toolchain)
    if(NOT XRAY_BUILD_WINDOWS_DX11)
        return()
    endif()

    enable_language(RC)

    if(XRAY_COMPILER_FAMILY STREQUAL "mingw" AND NOT CMAKE_RC_COMPILER)
        message(FATAL_ERROR "MinGW Windows builds require CMAKE_RC_COMPILER, normally x86_64-w64-mingw32-windres.")
    endif()

    if(XRAY_COMPILER_FAMILY STREQUAL "mingw")
        message(STATUS "  resource compiler: ${CMAKE_RC_COMPILER}")
    endif()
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
