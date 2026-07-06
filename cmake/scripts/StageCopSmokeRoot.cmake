function(xray_require_path var_name description)
    if(NOT DEFINED ${var_name} OR "${${var_name}}" STREQUAL "")
        message(FATAL_ERROR "${description} is required. Configure with -D${var_name}=<path>.")
    endif()
endfunction()

function(xray_real_path out_var input_path)
    file(REAL_PATH "${input_path}" _resolved BASE_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}" EXPAND_TILDE)
    set(${out_var} "${_resolved}" PARENT_SCOPE)
endfunction()

function(xray_assert_smoke_root_is_safe source_root smoke_root)
    xray_real_path(_source_root "${source_root}")

    if(IS_SYMLINK "${smoke_root}")
        message(FATAL_ERROR "XRAY_SMOKE_ROOT must not be a symlink: ${smoke_root}")
    endif()

    if(EXISTS "${smoke_root}")
        xray_real_path(_smoke_real "${smoke_root}")
    else()
        get_filename_component(_smoke_parent "${smoke_root}" DIRECTORY)
        file(MAKE_DIRECTORY "${_smoke_parent}")
        xray_real_path(_smoke_parent_real "${_smoke_parent}")
        get_filename_component(_smoke_name "${smoke_root}" NAME)
        set(_smoke_real "${_smoke_parent_real}/${_smoke_name}")
    endif()

    if(_smoke_real STREQUAL _source_root)
        message(FATAL_ERROR "XRAY_SMOKE_ROOT must not be the source game root: ${_source_root}")
    endif()

    string(FIND "${_smoke_real}/" "${_source_root}/" _inside_source)
    if(_inside_source EQUAL 0)
        message(FATAL_ERROR "XRAY_SMOKE_ROOT must not be inside XRAY_COP_ROOT. Source: ${_source_root}; smoke root: ${_smoke_real}")
    endif()

    set(_known_steam_root "/extra/SteamLibrary/steamapps/common/Stalker Call of Pripyat")
    if(_smoke_real STREQUAL _known_steam_root)
        message(FATAL_ERROR "XRAY_SMOKE_ROOT refuses to point at the Steam Call of Pripyat install.")
    endif()
endfunction()

function(xray_stage_asset_dir source_root smoke_root name mode)
    set(_source "${source_root}/${name}")
    set(_dest "${smoke_root}/${name}")

    if(NOT EXISTS "${_source}")
        message(STATUS "Skipping missing CoP asset directory: ${_source}")
        return()
    endif()

    file(REMOVE_RECURSE "${_dest}")
    if(mode STREQUAL "copy")
        file(COPY "${_source}" DESTINATION "${smoke_root}")
    elseif(mode STREQUAL "symlink")
        execute_process(
            COMMAND "${CMAKE_COMMAND}" -E create_symlink "${_source}" "${_dest}"
            RESULT_VARIABLE _symlink_result
        )
        if(NOT _symlink_result EQUAL 0)
            message(FATAL_ERROR "Failed to symlink ${_dest} -> ${_source}")
        endif()
    else()
        message(FATAL_ERROR "Unsupported XRAY_SMOKE_ASSET_MODE='${mode}'. Expected symlink or copy.")
    endif()
endfunction()

function(xray_copy_if_exists source dest_dir out_var)
    if(EXISTS "${source}")
        file(COPY "${source}" DESTINATION "${dest_dir}")
        get_filename_component(_name "${source}" NAME)
        set(_files ${${out_var}})
        list(APPEND _files "${_name}")
        list(REMOVE_DUPLICATES _files)
        set(${out_var} "${_files}" PARENT_SCOPE)
    endif()
endfunction()

xray_require_path(XRAY_COP_ROOT "XRAY_COP_ROOT")
xray_require_path(XRAY_SMOKE_ROOT "XRAY_SMOKE_ROOT")
xray_require_path(XRAY_GAME_BIN_DIR "XRAY_GAME_BIN_DIR")
xray_require_path(XRAY_SMOKE_PRIMARY_EXE "XRAY_SMOKE_PRIMARY_EXE")

if(NOT EXISTS "${XRAY_COP_ROOT}/fsgame.ltx")
    message(FATAL_ERROR "XRAY_COP_ROOT does not contain fsgame.ltx: ${XRAY_COP_ROOT}")
endif()

if(NOT EXISTS "${XRAY_SMOKE_PRIMARY_EXE}")
    message(FATAL_ERROR "Primary smoke executable does not exist: ${XRAY_SMOKE_PRIMARY_EXE}")
endif()

xray_assert_smoke_root_is_safe("${XRAY_COP_ROOT}" "${XRAY_SMOKE_ROOT}")

file(MAKE_DIRECTORY
    "${XRAY_SMOKE_ROOT}"
    "${XRAY_SMOKE_ROOT}/bin"
    "${XRAY_SMOKE_ROOT}/_appdata_/logs"
    "${XRAY_SMOKE_ROOT}/_appdata_/savedgames"
    "${XRAY_SMOKE_ROOT}/_appdata_/screenshots"
)

file(COPY "${XRAY_COP_ROOT}/fsgame.ltx" DESTINATION "${XRAY_SMOKE_ROOT}")

set(_asset_dirs
    gamedata
    levels
    localization
    mp
    patches
    resources
)

foreach(_asset_dir IN LISTS _asset_dirs)
    xray_stage_asset_dir("${XRAY_COP_ROOT}" "${XRAY_SMOKE_ROOT}" "${_asset_dir}" "${XRAY_SMOKE_ASSET_MODE}")
endforeach()

file(GLOB _stale_smoke_exes "${XRAY_SMOKE_ROOT}/bin/*.exe")
if(_stale_smoke_exes)
    file(REMOVE ${_stale_smoke_exes})
endif()

set(_staged_files)
xray_copy_if_exists("${XRAY_SMOKE_PRIMARY_EXE}" "${XRAY_SMOKE_ROOT}/bin" _staged_files)

foreach(_dll IN LISTS XRAY_MINGW_RUNTIME_DLLS)
    if(XRAY_MINGW_RUNTIME_DIR AND EXISTS "${XRAY_MINGW_RUNTIME_DIR}/${_dll}")
        xray_copy_if_exists("${XRAY_MINGW_RUNTIME_DIR}/${_dll}" "${XRAY_SMOKE_ROOT}/bin" _staged_files)
    else()
        message(WARNING "MinGW runtime DLL not staged; configure XRAY_MINGW_RUNTIME_DIR if needed: ${_dll}")
    endif()
endforeach()

foreach(_dll IN LISTS XRAY_SDK_RUNTIME_DLLS)
    if(XRAY_SDK_BINARIES_DIR AND EXISTS "${XRAY_SDK_BINARIES_DIR}/${_dll}")
        xray_copy_if_exists("${XRAY_SDK_BINARIES_DIR}/${_dll}" "${XRAY_SMOKE_ROOT}/bin" _staged_files)
        if(_dll STREQUAL "discord_game_sdk.dll")
            message(STATUS "Staging discord_game_sdk.dll; checked-in Discord SDK is an import library plus DLL, not a static linkable SDK.")
        endif()
    else()
        message(WARNING "SDK runtime DLL not staged because it was not found: ${_dll}")
    endif()
endforeach()

if(EXISTS "${XRAY_GAME_BIN_DIR}")
    file(GLOB _staged_runtime_dlls "${XRAY_GAME_BIN_DIR}/*.dll")
    foreach(_dll IN LISTS _staged_runtime_dlls)
        xray_copy_if_exists("${_dll}" "${XRAY_SMOKE_ROOT}/bin" _staged_files)
    endforeach()
endif()

set(_optional_dlls
    D3DCOMPILER_47.dll
    d3dx11_43.dll
    d3dx9_43.dll
)

foreach(_extra_dir IN LISTS XRAY_SMOKE_EXTRA_DLL_DIRS)
    foreach(_dll IN LISTS _optional_dlls)
        xray_copy_if_exists("${_extra_dir}/${_dll}" "${XRAY_SMOKE_ROOT}/bin" _staged_files)
    endforeach()
endforeach()

message(STATUS "Staged CoP smoke root: ${XRAY_SMOKE_ROOT}")
message(STATUS "  source root: ${XRAY_COP_ROOT}")
message(STATUS "  asset mode: ${XRAY_SMOKE_ASSET_MODE}")
message(STATUS "  staged bin files:${_staged_files}")
message(STATUS "  DirectX helper DLLs are not staged by default; use Wine/Proton or explicit XRAY_SMOKE_EXTRA_DLL_DIRS when needed.")
