include_guard(GLOBAL)

function(xray_add_system_import_target target_name)
    set(options)
    set(one_value_args)
    set(multi_value_args LIBRARIES)
    cmake_parse_arguments(XRAY_IMPORT "${options}" "${one_value_args}" "${multi_value_args}" ${ARGN})

    if(NOT XRAY_IMPORT_LIBRARIES)
        message(FATAL_ERROR "xray_add_system_import_target(${target_name}) requires LIBRARIES.")
    endif()

    if(NOT TARGET ${target_name})
        add_library(${target_name} INTERFACE IMPORTED GLOBAL)
        set_target_properties(${target_name} PROPERTIES
            INTERFACE_LINK_LIBRARIES "${XRAY_IMPORT_LIBRARIES}"
        )
    endif()
endfunction()

function(xray_configure_default_import_targets)
    if(NOT XRAY_BUILD_WINDOWS_DX11)
        return()
    endif()

    xray_add_system_import_target(xray_import_winmm LIBRARIES winmm)
    xray_add_system_import_target(xray_import_vfw32 LIBRARIES vfw32)
    xray_add_system_import_target(xray_import_ws2_32 LIBRARIES ws2_32)
    xray_add_system_import_target(xray_import_d3d11 LIBRARIES d3d11)
    xray_add_system_import_target(xray_import_dxgi LIBRARIES dxgi)
    xray_add_system_import_target(xray_import_d3d10 LIBRARIES d3d10)
    xray_add_system_import_target(xray_import_dxguid LIBRARIES dxguid)
    if(MINGW)
        # Match the D3D compiler runtime shipped with the original R4
        # executables and accepted by the smoke-root staging contract.
        set(xray_d3dcompiler_library d3dcompiler_47)
    else()
        set(xray_d3dcompiler_library d3dcompiler)
    endif()
    xray_add_system_import_target(xray_import_d3dcompiler LIBRARIES ${xray_d3dcompiler_library})

    set(XRAY_DEFAULT_IMPORT_TARGETS
        xray_import_winmm
        xray_import_vfw32
        xray_import_ws2_32
        xray_import_d3d11
        xray_import_dxgi
        xray_import_d3d10
        xray_import_dxguid
        xray_import_d3dcompiler
        CACHE INTERNAL "Default imported system libraries for Windows DX11 targets."
    )
endfunction()
