# Runs game code that needs the engine globals, so it links the objects of the
# engine executable and replaces their main(). See tests/r5_model_lifetime.
add_library(xray_lua_server_object_test_objects OBJECT LuaServerObjectTests.cpp)
xray_apply_target_defaults(xray_lua_server_object_test_objects)
target_compile_features(xray_lua_server_object_test_objects PRIVATE cxx_std_20)
target_compile_definitions(xray_lua_server_object_test_objects PRIVATE
    $<TARGET_PROPERTY:xrGame,COMPILE_DEFINITIONS>
)
target_include_directories(xray_lua_server_object_test_objects PRIVATE
    $<TARGET_PROPERTY:xrGame,INCLUDE_DIRECTORIES>
)

add_executable(xray_lua_server_object_tests
    $<TARGET_OBJECTS:xray_lua_server_object_test_objects>
    $<TARGET_OBJECTS:xrEngine>
)
target_link_libraries(xray_lua_server_object_tests PRIVATE
    $<TARGET_PROPERTY:xrEngine,LINK_LIBRARIES>
)
target_link_options(xray_lua_server_object_tests PRIVATE -Wl,--wrap=main)
xray_stage_dxc_runtime(xray_lua_server_object_tests)

set_target_properties(xray_lua_server_object_tests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
)

add_test(NAME xray.lua_server_objects COMMAND xray_lua_server_object_tests
    WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
# Without its fast lists, glibc checks a freed block when it is next used.
set_tests_properties(xray.lua_server_objects PROPERTIES
    ENVIRONMENT "GLIBC_TUNABLES=glibc.malloc.tcache_count=0:glibc.malloc.mxfast=0"
)
