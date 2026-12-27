add_executable(xray_fixed_list_tests FixedListTests.cpp)

xray_apply_target_defaults(xray_fixed_list_tests)
xray_target_core_pch(xray_fixed_list_tests)
target_link_libraries(xray_fixed_list_tests PRIVATE xrCDB xrCore)

set_target_properties(xray_fixed_list_tests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
)

add_test(NAME xray.fixed_lists COMMAND xray_fixed_list_tests)
