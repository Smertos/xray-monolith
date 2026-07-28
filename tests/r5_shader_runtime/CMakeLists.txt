add_executable(xray_r5_shader_runtime_tests
    R5ShaderRuntimeTests.cpp
)

xray_apply_target_defaults(xray_r5_shader_runtime_tests)
target_link_libraries(xray_r5_shader_runtime_tests PRIVATE xrRenderPC_R5ShaderRuntime)

set_target_properties(xray_r5_shader_runtime_tests PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS YES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
)

add_test(NAME xray.r5_shader_runtime COMMAND xray_r5_shader_runtime_tests)

add_executable(xray_r5_spirv_metadata_tests
    R5SpirvMetadataTests.cpp
)

xray_apply_target_defaults(xray_r5_spirv_metadata_tests)
target_link_libraries(xray_r5_spirv_metadata_tests PRIVATE xrRenderPC_R5ShaderRuntime)

set_target_properties(xray_r5_spirv_metadata_tests PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS YES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
)

add_test(NAME xray.r5_spirv_metadata COMMAND xray_r5_spirv_metadata_tests)
