# These tests run game and engine code that needs the engine globals. So they
# link the objects of the engine executable and replace its main().
# Tests that replace functions of the OpenAL library or use limits of Linux
set(_linux_tests)
if(XRAY_BUILD_NATIVE_LINUX)
    set(_linux_tests
        xray.sound_device ../sound_device/SoundDeviceTests.cpp
        xray.saved_games ../saved_games/SavedGameTests.cpp
        xray.r5_capture_loop ../r5_capture_loop/R5CaptureLoopTests.cpp
    )
endif()

xray_add_test_group(xray_engine_tests
    OBJECT_LIBRARY xray_engine_test_objects
    DRIVER_INCLUDE "${CMAKE_CURRENT_SOURCE_DIR}/EngineTestMain.h"
    TESTS
        xray.lua_server_objects ../lua_server_objects/LuaServerObjectTests.cpp
        xray.dialog_cursor ../dialog_cursor/DialogCursorTests.cpp
        xray.video_settings ../video_settings/VideoSettingsTests.cpp
        ${_linux_tests}
        xray.options_menu ../options_menu/OptionsMenuTests.cpp
        xray.trade_window ../trade_window/TradeWindowTests.cpp
        xray.ownership_events ../ownership_events/OwnershipEventTests.cpp
        xray.stalker_items ../stalker_items/StalkerItemTests.cpp
        xray.relcase_receivers ../relcase_receivers/RelcaseReceiverTests.cpp
        xray.collision_tree ../collision_tree/CollisionTreeTests.cpp
        xray.main_menu_escape ../main_menu_escape/MainMenuEscapeTests.cpp
        xray.loading_frames ../loading_frames/LoadingFrameTests.cpp
        xray.frame_limiter ../frame_limiter/FrameLimiterTests.cpp
        xray.lua_collector ../lua_collector/LuaCollectorTests.cpp
        xray.space_restrictions ../space_restrictions/SpaceRestrictionTests.cpp
        xray.r5_model_lifetime ../r5_model_lifetime/R5ModelLifetimeTests.cpp
        xray.r5_skeleton ../r5_skeleton/R5SkeletonTests.cpp
        xray.r5_level_loading ../r5_level_loading/R5LevelLoadingTests.cpp
)

# Its headers define macros such as Log.
set_source_files_properties(../collision_tree/CollisionTreeTests.cpp PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
# It looks into the grass of R5, whose class differs from that of the other renderers.
set_source_files_properties(../r5_level_loading/R5LevelLoadingTests.cpp PROPERTIES
    SKIP_UNITY_BUILD_INCLUSION ON
    COMPILE_DEFINITIONS XRAY_R5_V1
)
# Its header and one of the physics define the same function.
set_source_files_properties(../r5_skeleton/R5SkeletonTests.cpp PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)

xray_apply_target_defaults(xray_engine_test_objects)
target_compile_definitions(xray_engine_test_objects PRIVATE
    $<TARGET_PROPERTY:xrGame,COMPILE_DEFINITIONS>
    XRAY_TEST_SCRIPTS="${CMAKE_SOURCE_DIR}/gamedata/scripts"
    XRAY_TEST_SHADERS="${CMAKE_SOURCE_DIR}/gamedata/shaders"
)
target_include_directories(xray_engine_test_objects PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    $<TARGET_PROPERTY:xrGame,INCLUDE_DIRECTORIES>
    $<TARGET_PROPERTY:xrRenderPC_R5,INTERFACE_INCLUDE_DIRECTORIES>
)

target_link_libraries(xray_engine_test_objects PRIVATE xray::volk)

target_sources(xray_engine_tests PRIVATE $<TARGET_OBJECTS:xrEngine>)
target_link_libraries(xray_engine_tests PRIVATE
    $<TARGET_PROPERTY:xrEngine,LINK_LIBRARIES>
)
target_link_options(xray_engine_tests PRIVATE -Wl,--wrap=main)
xray_stage_dxc_runtime(xray_engine_tests)

# Without its fast lists, glibc checks a freed block when it is next used.
set_tests_properties(xray.lua_server_objects xray.space_restrictions PROPERTIES
    ENVIRONMENT "GLIBC_TUNABLES=glibc.malloc.tcache_count=0:glibc.malloc.mxfast=0"
)

# Exit code 77: no Vulkan device, for example on a build machine without a driver.
set_tests_properties(xray.r5_level_loading PROPERTIES SKIP_RETURN_CODE 77)
if(XRAY_BUILD_NATIVE_LINUX)
    set_tests_properties(xray.r5_capture_loop PROPERTIES SKIP_RETURN_CODE 77)
endif()

if(XRAY_BUILD_NATIVE_LINUX)
    add_test(NAME xray.sound_no_driver COMMAND xray_engine_tests SoundDeviceTests no-driver
        WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
endif()
