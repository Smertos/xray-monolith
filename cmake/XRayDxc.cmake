include_guard(GLOBAL)

function(xray_configure_dxc)
    if(TARGET xray_dxc)
        return()
    endif()

    set(_dxc_root "${XRAY_SOURCE_DIR}/3rd party/dxc")
    set(_dxc_include_dir "${_dxc_root}/include")
    if(NOT EXISTS "${_dxc_include_dir}/dxc/dxcapi.h")
        message(FATAL_ERROR "Vendored DXC headers are missing: ${_dxc_include_dir}")
    endif()

    if(WIN32)
        set(_dxc_runtime "${_dxc_root}/bin/windows-x64/dxcompiler.dll")
        set(_dxc_import_library "${_dxc_root}/lib/windows-x64/dxcompiler.lib")
        if(NOT EXISTS "${_dxc_runtime}" OR NOT EXISTS "${_dxc_import_library}")
            message(FATAL_ERROR "Vendored Windows DXC artifacts are incomplete: ${_dxc_root}")
        endif()

        add_library(xray_dxc SHARED IMPORTED GLOBAL)
        set_target_properties(xray_dxc PROPERTIES
            IMPORTED_LOCATION "${_dxc_runtime}"
            IMPORTED_IMPLIB "${_dxc_import_library}"
            INTERFACE_INCLUDE_DIRECTORIES "${_dxc_include_dir}"
        )
    elseif(XW_WINDOWS)
        set(_dxc_runtime "${_dxc_root}/bin/windows-x64/dxcompiler.dll")
        add_library(xray_dxc SHARED IMPORTED GLOBAL)
        set_target_properties(xray_dxc PROPERTIES IMPORTED_LOCATION "${_dxc_runtime}" IMPORTED_IMPLIB "${XW_IMP}/dxcompiler.lib" INTERFACE_INCLUDE_DIRECTORIES "${_dxc_include_dir}")
    elseif(UNIX)
        set(_dxc_runtime "${_dxc_root}/lib/linux-x86_64/libdxcompiler.so")
        if(NOT EXISTS "${_dxc_runtime}")
            message(FATAL_ERROR "Vendored Linux DXC artifact is missing: ${_dxc_runtime}")
        endif()

        add_library(xray_dxc SHARED IMPORTED GLOBAL)
        set_target_properties(xray_dxc PROPERTIES
            IMPORTED_LOCATION "${_dxc_runtime}"
            INTERFACE_INCLUDE_DIRECTORIES "${_dxc_include_dir}"
        )
    else()
        message(FATAL_ERROR "DXC is not vendored for this platform")
    endif()

    add_library(xray::dxc ALIAS xray_dxc)
    set(XRAY_DXC_RUNTIME "${_dxc_runtime}" CACHE INTERNAL "Vendored DXC runtime library")
endfunction()

function(xray_stage_dxc_runtime target)
    if(NOT TARGET ${target} OR NOT TARGET xray_dxc)
        message(FATAL_ERROR "xray_stage_dxc_runtime requires an existing target and xray_dxc")
    endif()

    add_custom_command(
        TARGET ${target}
        POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "$<TARGET_FILE:xray_dxc>"
            "$<TARGET_FILE_DIR:${target}>"
        COMMENT "Staging the DXC runtime beside $<TARGET_FILE_NAME:${target}>"
        VERBATIM
    )

    if(UNIX AND NOT XW_WINDOWS)
        set_property(TARGET ${target} APPEND PROPERTY BUILD_RPATH "$ORIGIN")
    endif()
endfunction()
