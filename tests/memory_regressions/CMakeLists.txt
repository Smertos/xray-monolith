# Runs game code that needs the engine globals, so it links the objects of the
# engine executable and replaces their main(). See tests/engine.
# The tested files are compiled here with AddressSanitizer, because most of
# these errors only read wrong memory and change no result.
set(_ode_source_dir "${XRAY_SOURCE_DIR}/3rd party/ode/ode/src")

add_library(xray_memory_regression_test_objects OBJECT
    MemoryRegressionTests.cpp
    "${XRAY_SOURCE_DIR}/xrGame/alife_object.cpp"
    "${XRAY_SOURCE_DIR}/xrGame/ui/UILines.cpp"
)
xray_apply_target_defaults(xray_memory_regression_test_objects)
target_compile_features(xray_memory_regression_test_objects PRIVATE cxx_std_20)
target_compile_definitions(xray_memory_regression_test_objects PRIVATE
    $<TARGET_PROPERTY:xrGame,COMPILE_DEFINITIONS>
)
target_include_directories(xray_memory_regression_test_objects PRIVATE
    $<TARGET_PROPERTY:xrGame,INCLUDE_DIRECTORIES>
    $<TARGET_PROPERTY:ode,INTERFACE_INCLUDE_DIRECTORIES>
)

xray_target_unity(xray_memory_regression_test_objects 0)

add_library(xray_memory_regression_ode_objects OBJECT "${_ode_source_dir}/step.cpp")
xray_apply_target_defaults(xray_memory_regression_ode_objects)
target_compile_definitions(xray_memory_regression_ode_objects PRIVATE
    $<TARGET_PROPERTY:ode,COMPILE_DEFINITIONS>
)
target_include_directories(xray_memory_regression_ode_objects PRIVATE
    $<TARGET_PROPERTY:ode,INCLUDE_DIRECTORIES>
)

foreach(_target IN ITEMS
    xray_memory_regression_test_objects
    xray_memory_regression_ode_objects
)
    target_compile_options(${_target} PRIVATE -fsanitize=address -fno-omit-frame-pointer)
endforeach()

add_executable(xray_memory_regression_tests
    $<TARGET_OBJECTS:xray_memory_regression_test_objects>
    $<TARGET_OBJECTS:xray_memory_regression_ode_objects>
    $<TARGET_OBJECTS:xrEngine>
)
target_link_libraries(xray_memory_regression_tests PRIVATE
    $<TARGET_PROPERTY:xrEngine,LINK_LIBRARIES>
)
target_link_options(xray_memory_regression_tests PRIVATE -fsanitize=address -Wl,--wrap=main)
xray_stage_dxc_runtime(xray_memory_regression_tests)

set_target_properties(xray_memory_regression_tests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
)

add_test(NAME xray.memory_regressions COMMAND xray_memory_regression_tests
    WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
# The rest of the engine is not instrumented, so containers that cross the
# boundary have no valid overflow marks. The engine globals are never freed.
set_tests_properties(xray.memory_regressions PROPERTIES
    ENVIRONMENT "ASAN_OPTIONS=detect_container_overflow=0:detect_leaks=0"
)
