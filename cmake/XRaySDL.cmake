include_guard(GLOBAL)

function(xray_configure_sdl3)
    set(XRAY_SDL3_DLL "" CACHE FILEPATH "Path to SDL3.dll used when no SDL3 CMake package exists for the target toolchain.")
    set(XRAY_SDL3_INCLUDE_DIR "" CACHE PATH "Directory containing SDL3/SDL.h used with XRAY_SDL3_DLL fallback.")

    set(_xray_legacy_sdl3_import_lib "${XRAY_BUILD_ROOT}/lib/${XRAY_BUILD_VARIANT}/libSDL3.dll.a")
    if(NOT DEFINED XRAY_SDL3_IMPORT_LIB OR XRAY_SDL3_IMPORT_LIB STREQUAL "${_xray_legacy_sdl3_import_lib}")
        set(XRAY_SDL3_IMPORT_LIB
            "${XRAY_LIBRARY_DIR}/libSDL3.dll.a"
            CACHE FILEPATH "Generated SDL3 import library path for the MinGW fallback." FORCE)
    endif()

    find_package(SDL3 CONFIG QUIET)
    if(TARGET SDL3::SDL3)
        set(XRAY_SDL3_TARGET SDL3::SDL3 CACHE INTERNAL "SDL3 target for xray.")
        return()
    endif()

    if(NOT XRAY_BUILD_MINGW)
        message(FATAL_ERROR "SDL3 was not found. Install an SDL3 CMake package for this toolchain or configure XRAY_SDL3_DLL and XRAY_SDL3_INCLUDE_DIR.")
    endif()

    if(NOT XRAY_SDL3_DLL OR NOT EXISTS "${XRAY_SDL3_DLL}")
        message(FATAL_ERROR "SDL3 was not found for MinGW. Configure XRAY_SDL3_DLL=<path-to-windows-SDL3.dll> and XRAY_SDL3_INCLUDE_DIR=<path-containing-SDL3/SDL.h>.")
    endif()

    if(NOT XRAY_SDL3_INCLUDE_DIR OR NOT EXISTS "${XRAY_SDL3_INCLUDE_DIR}/SDL3/SDL.h")
        message(FATAL_ERROR "XRAY_SDL3_INCLUDE_DIR must contain SDL3/SDL.h.")
    endif()

    find_program(XRAY_DLLTOOL NAMES ${XRAY_MINGW_TRIPLET}-dlltool dlltool llvm-dlltool REQUIRED)
    find_program(XRAY_GENDEF NAMES gendef REQUIRED)

    set(_sdl3_def "${CMAKE_CURRENT_BINARY_DIR}/SDL3.def")
    set(_sdl3_include_root "${CMAKE_CURRENT_BINARY_DIR}/sdl3-include")
    get_filename_component(_sdl3_import_lib_dir "${XRAY_SDL3_IMPORT_LIB}" DIRECTORY)
    file(MAKE_DIRECTORY "${_sdl3_include_root}/SDL3")

    add_custom_command(
        OUTPUT "${_sdl3_def}" "${XRAY_SDL3_IMPORT_LIB}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "$<SHELL_PATH:${_sdl3_import_lib_dir}>"
        COMMAND "${XRAY_GENDEF}" "$<SHELL_PATH:${XRAY_SDL3_DLL}>"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different SDL3.def "$<SHELL_PATH:${_sdl3_def}>"
        COMMAND "${XRAY_DLLTOOL}" -d "$<SHELL_PATH:${_sdl3_def}>" -l "$<SHELL_PATH:${XRAY_SDL3_IMPORT_LIB}>" -D SDL3.dll
        WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
        DEPENDS "${XRAY_SDL3_DLL}"
        COMMENT "Generating SDL3 MinGW import library"
        VERBATIM
    )
    add_custom_command(
        OUTPUT "${_sdl3_include_root}/SDL3/SDL.h"
        COMMAND "${CMAKE_COMMAND}" -E copy_directory "$<SHELL_PATH:${XRAY_SDL3_INCLUDE_DIR}/SDL3>" "$<SHELL_PATH:${_sdl3_include_root}/SDL3>"
        DEPENDS "${XRAY_SDL3_INCLUDE_DIR}/SDL3/SDL.h"
        COMMENT "Copying SDL3 headers for MinGW"
        VERBATIM
    )

    add_custom_target(xray_sdl3_import_lib DEPENDS "${XRAY_SDL3_IMPORT_LIB}")
    add_custom_target(xray_sdl3_headers DEPENDS "${_sdl3_include_root}/SDL3/SDL.h")

    add_library(xray_sdl3_fallback INTERFACE)
    add_dependencies(xray_sdl3_fallback xray_sdl3_import_lib xray_sdl3_headers)
    target_include_directories(xray_sdl3_fallback INTERFACE "${_sdl3_include_root}")
    target_link_libraries(xray_sdl3_fallback INTERFACE "${XRAY_SDL3_IMPORT_LIB}")

    set(XRAY_SDL3_TARGET xray_sdl3_fallback CACHE INTERNAL "SDL3 target for xray.")
endfunction()
