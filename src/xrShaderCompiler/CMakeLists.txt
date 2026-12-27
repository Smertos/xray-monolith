include(XRayDxc)
xray_configure_dxc()

add_library(xrShaderCompiler STATIC
    ShaderCompiler.cpp
    ShaderCompiler.h
)

xray_apply_target_defaults(xrShaderCompiler)
set_target_properties(xrShaderCompiler PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS YES
)

target_include_directories(xrShaderCompiler PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(xrShaderCompiler PRIVATE xray::dxc)
target_compile_definitions(xrShaderCompiler PRIVATE
    XRAY_DXC_IDENTITY="Microsoft DirectXShaderCompiler ${XRAY_DXC_VERSION}"
)
