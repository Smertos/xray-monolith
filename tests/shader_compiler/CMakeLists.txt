add_executable(xray_shader_compiler_tests
    ShaderCompilerTests.cpp
)

xray_apply_target_defaults(xray_shader_compiler_tests)
target_link_libraries(xray_shader_compiler_tests PRIVATE xrShaderCompiler)
xray_stage_dxc_runtime(xray_shader_compiler_tests)
if(XRAY_BUILD_MINGW)
    xray_stage_runtime_dlls(xray_shader_compiler_tests NO_AGGREGATE)
endif()

set_target_properties(xray_shader_compiler_tests PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS YES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
)

add_test(NAME xray.shader_compiler COMMAND xray_shader_compiler_tests)
