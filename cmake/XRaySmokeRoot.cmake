include_guard(GLOBAL)

function(xray_configure_smoke_root_options)
    set(XRAY_COP_ROOT "" CACHE PATH "Read-only source S.T.A.L.K.E.R. Call of Pripyat game root for smoke staging.")
    set(XRAY_SMOKE_ROOT "${XRAY_BUILD_ROOT}/runtime/cop-smoke" CACHE PATH "CMake-owned staged game root for Wine/Proton smoke tests.")
    set(XRAY_SMOKE_ASSET_MODE "symlink" CACHE STRING "How smoke root asset directories are staged: symlink or copy.")
    set_property(CACHE XRAY_SMOKE_ASSET_MODE PROPERTY STRINGS symlink copy)

    if(DEFINED XRAY_MINGW_TRIPLET AND EXISTS "/usr/${XRAY_MINGW_TRIPLET}/bin")
        set(_xray_mingw_runtime_default "/usr/${XRAY_MINGW_TRIPLET}/bin")
    else()
        set(_xray_mingw_runtime_default "")
    endif()

    option(XRAY_STAGE_RUNTIME_DLLS "Stage runtime DLLs beside produced Windows executables." ON)
    set(XRAY_MINGW_RUNTIME_DIR "${_xray_mingw_runtime_default}" CACHE PATH "Directory containing MinGW runtime DLLs for executable and smoke staging.")
    set(XRAY_MINGW_RUNTIME_DLLS "libgcc_s_seh-1.dll;libstdc++-6.dll;libwinpthread-1.dll" CACHE STRING "Semicolon-separated MinGW runtime DLLs staged beside MinGW executables.")
    set(XRAY_SDK_RUNTIME_DLLS "icudt65.dll;icuuc65.dll;tbb.dll;soft_oal.dll;discord_game_sdk.dll" CACHE STRING "Semicolon-separated non-DirectX SDK runtime DLLs staged beside Windows executables.")
    set(XRAY_SMOKE_EXTRA_DLL_DIRS "" CACHE STRING "Semicolon-separated directories searched for optional smoke runtime DLLs.")
endfunction()

function(xray_add_cop_smoke_root_target)
    if(NOT XRAY_BUILD_WINDOWS_DX11)
        return()
    endif()

    if(NOT TARGET xrEngine)
        message(FATAL_ERROR "xray_add_cop_smoke_root_target requires target xrEngine.")
    endif()

    set(_xray_smoke_root_dependencies xrEngine)
    if(TARGET xray_stage_runtime_dlls)
        set(_xray_smoke_root_dependencies xray_stage_runtime_dlls)
    endif()

    add_custom_target(
        xray_stage_cop_smoke_root
        COMMAND "${CMAKE_COMMAND}"
            "-DXRAY_COP_ROOT=${XRAY_COP_ROOT}"
            "-DXRAY_SMOKE_ROOT=${XRAY_SMOKE_ROOT}"
            "-DXRAY_SMOKE_ASSET_MODE=${XRAY_SMOKE_ASSET_MODE}"
            "-DXRAY_GAME_BIN_DIR=${XRAY_GAME_BIN_DIR}"
            "-DXRAY_SMOKE_PRIMARY_EXE=$<TARGET_FILE:xrEngine>"
            "-DXRAY_MINGW_RUNTIME_DIR=${XRAY_MINGW_RUNTIME_DIR}"
            "-DXRAY_MINGW_RUNTIME_DLLS=${XRAY_MINGW_RUNTIME_DLLS}"
            "-DXRAY_SDK_BINARIES_DIR=${XRAY_SDK_DIR}/binaries"
            "-DXRAY_SDK_RUNTIME_DLLS=${XRAY_SDK_RUNTIME_DLLS}"
            "-DXRAY_SMOKE_EXTRA_DLL_DIRS=${XRAY_SMOKE_EXTRA_DLL_DIRS}"
            -P "${CMAKE_SOURCE_DIR}/cmake/scripts/StageCopSmokeRoot.cmake"
        DEPENDS ${_xray_smoke_root_dependencies}
        COMMENT "Staging Call of Pripyat smoke root at ${XRAY_SMOKE_ROOT}"
        VERBATIM
    )
endfunction()
