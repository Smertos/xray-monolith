# The test runs the real renderer interface and physics shell, which need the
# engine globals. It therefore links the objects of the engine executable and
# replaces their main().
add_executable(xray_r5_model_lifetime_tests
    R5ModelLifetimeTests.cpp
    $<TARGET_OBJECTS:xrEngine>
)

xray_apply_target_defaults(xray_r5_model_lifetime_tests)
target_compile_features(xray_r5_model_lifetime_tests PRIVATE cxx_std_20)
target_compile_definitions(xray_r5_model_lifetime_tests PRIVATE
    $<TARGET_PROPERTY:xrEngine,COMPILE_DEFINITIONS>
)
target_include_directories(xray_r5_model_lifetime_tests PRIVATE
    $<TARGET_PROPERTY:xrEngine,INCLUDE_DIRECTORIES>
)
target_link_libraries(xray_r5_model_lifetime_tests PRIVATE
    $<TARGET_PROPERTY:xrEngine,LINK_LIBRARIES>
)
target_link_options(xray_r5_model_lifetime_tests PRIVATE
    -Wl,--wrap=main
)
xray_stage_dxc_runtime(xray_r5_model_lifetime_tests)

set_target_properties(xray_r5_model_lifetime_tests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
)

add_test(NAME xray.r5_model_lifetime COMMAND xray_r5_model_lifetime_tests
    WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
