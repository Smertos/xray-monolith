cmake_minimum_required(VERSION 3.25)

project(xray_monolith LANGUAGES C CXX)

include(CTest)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

include(XRayOptions)
include(XRayCompiler)
include(XRayResources)
include(XRayTargets)
include(XRayVcxproj)

xray_configure_options()
xray_configure_cxx_standard()
xray_configure_ccache()
xray_configure_code_generation()
xray_configure_sanitizer()
xray_configure_output_directories()
xray_create_build_settings_target()

if(XRAY_PORTABLE)
    if(XRAY_BUILD_VARIANT STREQUAL "r5-vulkan")
        include(XRaySDL)
        xray_configure_sdl3()
    endif()
else()
    include(XRayImports)
    include(XRaySmokeRoot)
    include(XRaySDL)

    xray_configure_smoke_root_options()
    xray_configure_default_import_targets()
    xray_configure_sdl3()
    xray_validate_resource_toolchain()
endif()

xray_print_configuration_summary()

add_custom_target(
    xray_config_summary
    COMMAND "${CMAKE_COMMAND}" -E echo "xray-monolith ${XRAY_BUILD_VARIANT} configured for ${XRAY_PLATFORM_FAMILY}/${XRAY_COMPILER_FAMILY}"
    VERBATIM
)

add_subdirectory(src)

# For tests that link the objects of xrEngine. CMake adds an entry for
# "import std" that other targets cannot use.
if(TARGET xrEngine)
    get_target_property(XRAY_ENGINE_LIBRARIES xrEngine LINK_LIBRARIES)
    list(FILTER XRAY_ENGINE_LIBRARIES EXCLUDE REGEX "cmake_cxx_std")
endif()

if(BUILD_TESTING)
    add_subdirectory(tests/platform_runtime)

    if(XRAY_BUILD_VARIANT STREQUAL "r5-vulkan")
        add_subdirectory(tests/shader_compiler)
        add_subdirectory(tests/r5_shader_runtime)
    endif()

    if(XRAY_PORTABLE)
        if(XRAY_BUILD_VARIANT STREQUAL "r5-vulkan")
            add_subdirectory(tests/core)
            add_subdirectory(tests/luabind_methods)
            add_subdirectory(tests/r5_vulkan_core)
            add_subdirectory(tests/engine)
            if(XRAY_BUILD_NATIVE_LINUX)
                if(NOT XRAY_MODULES)
                    # It checks include directories, and one target holds all modules.
                    add_subdirectory(tests/native_r5_contract)
                endif()
                add_subdirectory(tests/window_modes)
                # The Windows toolchain has no AddressSanitizer, and it cannot be
                # combined with ThreadSanitizer.
                if(NOT XRAY_SANITIZER STREQUAL "thread")
                    add_subdirectory(tests/memory_regressions)
                endif()
            endif()
            add_subdirectory(tests/native_allocator)
        endif()
    endif()

    if(NOT XRAY_BUILD_VARIANT STREQUAL "linux-gcc")
        add_subdirectory(tests/input_system)
        add_subdirectory(tests/input_dispatch)
        add_subdirectory(tests/sdl_keyboard_translation)
        add_subdirectory(tests/input_migration_contract)
        add_subdirectory(tests/quit_lifecycle)
        add_subdirectory(tests/image_codec)
        add_subdirectory(tests/screenshot_request)
    endif()
endif()

if(NOT XRAY_PORTABLE)
    add_subdirectory(tools/archive_probe)
    xray_add_cop_smoke_root_target()
endif()
