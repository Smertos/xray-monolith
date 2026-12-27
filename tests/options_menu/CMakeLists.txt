# Runs game code that needs the engine globals, so it links the objects of the
# engine executable and replaces their main(). See tests/r5_model_lifetime.
add_library(xray_options_menu_test_objects OBJECT OptionsMenuTests.cpp)
xray_apply_target_defaults(xray_options_menu_test_objects)
target_compile_features(xray_options_menu_test_objects PRIVATE cxx_std_20)
target_compile_definitions(xray_options_menu_test_objects PRIVATE
    $<TARGET_PROPERTY:xrGame,COMPILE_DEFINITIONS>
    XRAY_TEST_SCRIPTS="${CMAKE_SOURCE_DIR}/gamedata/scripts"
)
target_include_directories(xray_options_menu_test_objects PRIVATE
    $<TARGET_PROPERTY:xrGame,INCLUDE_DIRECTORIES>
)

add_executable(xray_options_menu_tests
    $<TARGET_OBJECTS:xray_options_menu_test_objects>
    $<TARGET_OBJECTS:xrEngine>
)
target_link_libraries(xray_options_menu_tests PRIVATE
    $<TARGET_PROPERTY:xrEngine,LINK_LIBRARIES>
)
target_link_options(xray_options_menu_tests PRIVATE -Wl,--wrap=main)
xray_stage_dxc_runtime(xray_options_menu_tests)

set_target_properties(xray_options_menu_tests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
)

add_test(NAME xray.options_menu COMMAND xray_options_menu_tests
    WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
