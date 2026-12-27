add_executable(xray_frustum_clip_tests FrustumClipTests.cpp)

xray_apply_target_defaults(xray_frustum_clip_tests)
xray_target_core_pch(xray_frustum_clip_tests)
target_link_libraries(xray_frustum_clip_tests PRIVATE xrCDB xrCore)

set_target_properties(xray_frustum_clip_tests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
)

add_test(NAME xray.frustum_clip COMMAND xray_frustum_clip_tests)
