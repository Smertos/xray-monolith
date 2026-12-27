include_guard(GLOBAL)

function(xray_configure_sdl3)
    if(XRAY_BUILD_PORTABLE_WINDOWS)
        # The official SDL release, which toolchain/windows/build.py unpacks.
        add_library(SDL3::SDL3 SHARED IMPORTED GLOBAL)
        set_target_properties(SDL3::SDL3 PROPERTIES
            IMPORTED_LOCATION "${XRAY_WINDOWS_ROOT}/sdl3/SDL3.dll"
            IMPORTED_IMPLIB "${XRAY_WINDOWS_ROOT}/sdl3/SDL3.dll"
            INTERFACE_INCLUDE_DIRECTORIES "${XRAY_WINDOWS_ROOT}/sdl3/include"
        )
        set(XRAY_SDL3_TARGET SDL3::SDL3 CACHE INTERNAL "SDL3 target for xray.")
        return()
    endif()

    set(XRAY_SDL3_DLL "" CACHE FILEPATH "Path to the SDL3.dll staged beside Windows executables.")

    find_package(SDL3 CONFIG QUIET)
    if(NOT TARGET SDL3::SDL3)
        message(FATAL_ERROR "SDL3 was not found. Install an SDL3 CMake package for this toolchain.")
    endif()

    set(XRAY_SDL3_TARGET SDL3::SDL3 CACHE INTERNAL "SDL3 target for xray.")
endfunction()
