cmake_minimum_required(VERSION 3.24)

project(xray_monolith LANGUAGES C CXX)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

include(XRayOptions)

xray_configure_options()
xray_configure_output_directories()
xray_print_configuration_summary()

add_custom_target(
    xray_config_summary
    COMMAND "${CMAKE_COMMAND}" -E echo "xray-monolith ${XRAY_BUILD_VARIANT} configured for ${XRAY_PLATFORM_FAMILY}/${XRAY_COMPILER_FAMILY}"
    VERBATIM
)

add_subdirectory(src)
