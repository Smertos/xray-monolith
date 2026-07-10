add_executable(xray_platform_runtime_tests PlatformRuntimeTests.cpp)

target_link_libraries(xray_platform_runtime_tests PRIVATE xrPlatformRuntime)
target_compile_features(xray_platform_runtime_tests PRIVATE cxx_std_17)

set_target_properties(xray_platform_runtime_tests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
)

if(NOT CMAKE_CROSSCOMPILING OR CMAKE_CROSSCOMPILING_EMULATOR)
    add_test(NAME xray.platform_runtime COMMAND xray_platform_runtime_tests)
endif()
