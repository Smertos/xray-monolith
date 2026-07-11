add_executable(xray_screenshot_request_tests
    ScreenshotRequestQueueTests.cpp
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/ScreenshotRequestQueue.cpp"
)

target_include_directories(xray_screenshot_request_tests PRIVATE
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender"
)
target_compile_features(xray_screenshot_request_tests PRIVATE cxx_std_17)

set_target_properties(xray_screenshot_request_tests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
)

if(NOT CMAKE_CROSSCOMPILING OR CMAKE_CROSSCOMPILING_EMULATOR)
    add_test(NAME xray.screenshot_request_queue COMMAND xray_screenshot_request_tests)
endif()

# Keep the host-readable integration contract available in cross builds where
# the target executable cannot run. GPU semantics remain covered by runtime
# smoke testing; this contract only checks the reviewed source routing.
add_test(
    NAME xray.screenshot_request_contract
    COMMAND "${CMAKE_COMMAND}"
        "-DXRAY_REPOSITORY_ROOT=${CMAKE_SOURCE_DIR}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/ScreenshotRequestContract.cmake"
)
