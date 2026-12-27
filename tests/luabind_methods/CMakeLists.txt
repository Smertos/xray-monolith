add_executable(xray_luabind_method_tests LuabindMethodTests.cpp)

xray_apply_target_defaults(xray_luabind_method_tests)
target_link_libraries(xray_luabind_method_tests PRIVATE luabind xrCore)

set_target_properties(xray_luabind_method_tests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
)

add_test(NAME xray.luabind_methods COMMAND xray_luabind_method_tests)
