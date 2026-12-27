add_executable(xray_input_dispatch_tests InputDispatchTests.cpp)

target_link_libraries(xray_input_dispatch_tests PRIVATE xrInputSystem)

set_target_properties(xray_input_dispatch_tests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
)

if(NOT CMAKE_CROSSCOMPILING OR CMAKE_CROSSCOMPILING_EMULATOR)
    add_test(NAME xray.input_dispatch COMMAND xray_input_dispatch_tests)
endif()
