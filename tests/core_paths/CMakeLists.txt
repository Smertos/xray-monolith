add_executable(xray_core_path_tests CorePathTests.cpp)

xray_apply_target_defaults(xray_core_path_tests)
xray_target_core_pch(xray_core_path_tests)
target_link_libraries(xray_core_path_tests PRIVATE xrCore)

set_target_properties(xray_core_path_tests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
)

add_test(NAME xray.core_paths COMMAND xray_core_path_tests)
