xray_add_test_group(xray_core_tests TESTS
    xray.core_paths ../core_paths/CorePathTests.cpp
    xray.file_locator_threads ../file_locator_threads/FileLocatorThreadTests.cpp
    xray.frustum_clip ../frustum_clip/FrustumClipTests.cpp
    # Defines ENGINE_API, so it comes last in a unity file.
    xray.fixed_lists ../fixed_lists/FixedListTests.cpp
)

xray_apply_target_defaults(xray_core_tests)
xray_target_core_pch(xray_core_tests)
target_sources(xray_core_tests PRIVATE EngineSymbols.cpp)
target_link_libraries(xray_core_tests PRIVATE xrCDB xrCore)
