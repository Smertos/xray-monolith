add_executable(xray_native_allocator_tests
    NativeAllocatorTests.cpp
)

xray_apply_target_defaults(xray_native_allocator_tests)
xray_target_core_pch(xray_native_allocator_tests)
# The compiler must not optimize the tested pairs away.
target_compile_options(xray_native_allocator_tests PRIVATE -O0)
target_link_libraries(xray_native_allocator_tests PRIVATE xrCore)

set_target_properties(xray_native_allocator_tests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
)

add_test(NAME xray.native_allocator COMMAND xray_native_allocator_tests)
