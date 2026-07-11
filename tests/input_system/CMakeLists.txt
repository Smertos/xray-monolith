add_executable(xray_input_system_tests InputSystemTests.cpp)

target_link_libraries(xray_input_system_tests PRIVATE xrInputSystem)
target_compile_features(xray_input_system_tests PRIVATE cxx_std_17)

set_target_properties(xray_input_system_tests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
)

if(NOT CMAKE_CROSSCOMPILING OR CMAKE_CROSSCOMPILING_EMULATOR)
    add_test(NAME xray.input_system COMMAND xray_input_system_tests)
endif()
