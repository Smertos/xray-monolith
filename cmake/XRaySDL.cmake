include_guard(GLOBAL)

function(xray_configure_sdl3)
    set(XRAY_SDL3_DLL "" CACHE FILEPATH "Path to the SDL3.dll staged beside Windows executables.")

    find_package(SDL3 CONFIG QUIET)
    if(NOT TARGET SDL3::SDL3)
        message(FATAL_ERROR "SDL3 was not found. Install an SDL3 CMake package for this toolchain.")
    endif()

    set(XRAY_SDL3_TARGET SDL3::SDL3 CACHE INTERNAL "SDL3 target for xray.")
endfunction()
