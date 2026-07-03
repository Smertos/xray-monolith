cmake_minimum_required(VERSION 3.24)

project(xray_monolith LANGUAGES C CXX)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

include(XRayOptions)
include(XRayCompiler)
include(XRayTargets)
include(XRayResources)
include(XRayImports)
include(XRayVcxproj)

xray_configure_options()
xray_configure_output_directories()
xray_configure_default_import_targets()
xray_create_build_settings_target()
xray_validate_resource_toolchain()
xray_print_configuration_summary()

add_custom_target(
    xray_config_summary
    COMMAND "${CMAKE_COMMAND}" -E echo "xray-monolith ${XRAY_BUILD_VARIANT} configured for ${XRAY_PLATFORM_FAMILY}/${XRAY_COMPILER_FAMILY}"
    VERBATIM
)

add_subdirectory(src)
