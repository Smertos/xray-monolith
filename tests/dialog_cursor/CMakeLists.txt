# Runs game code that needs the engine globals, so it links the objects of the
# engine executable and replaces their main(). See tests/r5_model_lifetime.
add_library(xray_dialog_cursor_test_objects OBJECT DialogCursorTests.cpp)
xray_apply_target_defaults(xray_dialog_cursor_test_objects)
target_compile_features(xray_dialog_cursor_test_objects PRIVATE cxx_std_20)
target_compile_definitions(xray_dialog_cursor_test_objects PRIVATE
    $<TARGET_PROPERTY:xrGame,COMPILE_DEFINITIONS>
)
target_include_directories(xray_dialog_cursor_test_objects PRIVATE
    $<TARGET_PROPERTY:xrGame,INCLUDE_DIRECTORIES>
)

add_executable(xray_dialog_cursor_tests
    $<TARGET_OBJECTS:xray_dialog_cursor_test_objects>
    $<TARGET_OBJECTS:xrEngine>
)
target_link_libraries(xray_dialog_cursor_tests PRIVATE
    $<TARGET_PROPERTY:xrEngine,LINK_LIBRARIES>
)
target_link_options(xray_dialog_cursor_tests PRIVATE -Wl,--wrap=main)
xray_stage_dxc_runtime(xray_dialog_cursor_tests)

set_target_properties(xray_dialog_cursor_tests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
)

add_test(NAME xray.dialog_cursor COMMAND xray_dialog_cursor_tests
    WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
