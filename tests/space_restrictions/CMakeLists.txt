# Runs game code that needs the engine globals, so it links the objects of the
# engine executable and replaces their main(). See tests/r5_model_lifetime.
add_library(xray_space_restriction_test_objects OBJECT SpaceRestrictionTests.cpp)
xray_apply_target_defaults(xray_space_restriction_test_objects)
target_compile_features(xray_space_restriction_test_objects PRIVATE cxx_std_20)
target_compile_definitions(xray_space_restriction_test_objects PRIVATE
    $<TARGET_PROPERTY:xrGame,COMPILE_DEFINITIONS>
)
target_include_directories(xray_space_restriction_test_objects PRIVATE
    $<TARGET_PROPERTY:xrGame,INCLUDE_DIRECTORIES>
)

add_executable(xray_space_restriction_tests
    $<TARGET_OBJECTS:xray_space_restriction_test_objects>
    $<TARGET_OBJECTS:xrEngine>
)
target_link_libraries(xray_space_restriction_tests PRIVATE
    $<TARGET_PROPERTY:xrEngine,LINK_LIBRARIES>
)
target_link_options(xray_space_restriction_tests PRIVATE -Wl,--wrap=main)
xray_stage_dxc_runtime(xray_space_restriction_tests)

set_target_properties(xray_space_restriction_tests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
)

add_test(NAME xray.space_restrictions COMMAND xray_space_restriction_tests
    WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
# Without its fast lists, glibc checks a freed block when it is next used.
set_tests_properties(xray.space_restrictions PROPERTIES
    ENVIRONMENT "GLIBC_TUNABLES=glibc.malloc.tcache_count=0:glibc.malloc.mxfast=0"
)
