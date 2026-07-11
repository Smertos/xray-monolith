add_executable(xray_quit_lifecycle_tests QuitLifecycleTests.cpp)

target_include_directories(xray_quit_lifecycle_tests PRIVATE
    "${CMAKE_SOURCE_DIR}/src/xrEngine"
)
target_compile_features(xray_quit_lifecycle_tests PRIVATE cxx_std_17)

set_target_properties(xray_quit_lifecycle_tests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
)

if(NOT CMAKE_CROSSCOMPILING OR CMAKE_CROSSCOMPILING_EMULATOR)
    add_test(NAME xray.quit_lifecycle COMMAND xray_quit_lifecycle_tests)
endif()

add_test(
    NAME xray.quit_routing_contract
    COMMAND "${CMAKE_COMMAND}"
        "-DXRAY_REPOSITORY_ROOT=${CMAKE_SOURCE_DIR}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/QuitRoutingContract.cmake"
)
