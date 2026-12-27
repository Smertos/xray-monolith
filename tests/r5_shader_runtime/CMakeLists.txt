xray_add_test_group(xray_r5_shader_runtime_tests TESTS
    xray.r5_shader_runtime R5ShaderRuntimeTests.cpp
    xray.r5_spirv_metadata R5SpirvMetadataTests.cpp
)

xray_apply_target_defaults(xray_r5_shader_runtime_tests)
target_link_libraries(xray_r5_shader_runtime_tests PRIVATE xrRenderPC_R5ShaderRuntime)

set_target_properties(xray_r5_shader_runtime_tests PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS YES
)
