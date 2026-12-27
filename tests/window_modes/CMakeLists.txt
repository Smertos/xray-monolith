add_executable(xray_window_mode_tests WindowModeTests.cpp)

xray_apply_target_defaults(xray_window_mode_tests)
target_link_libraries(xray_window_mode_tests PRIVATE xrSdlPlatformRuntime)

set_target_properties(xray_window_mode_tests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
)

# Real window systems need a server or a compositor; run the test there by hand
# with SDL_VIDEO_DRIVER=x11 or wayland.
add_test(NAME xray.window_modes COMMAND xray_window_mode_tests)
set_tests_properties(xray.window_modes PROPERTIES ENVIRONMENT "SDL_VIDEO_DRIVER=dummy")
