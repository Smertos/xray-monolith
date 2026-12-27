add_test(
    NAME xray.image_codec_contract
    COMMAND "${CMAKE_COMMAND}"
        "-DXRAY_REPOSITORY_ROOT=${CMAKE_SOURCE_DIR}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/ImageCodecContract.cmake"
)

# xrImageCodec is deliberately a leaf module. Keep engine/platform dependencies
# out of its link interface even when later screenshot work grows around it.
get_target_property(xray_image_codec_links xrImageCodec LINK_LIBRARIES)
if(NOT xray_image_codec_links STREQUAL "xray_build_settings")
    message(FATAL_ERROR "xrImageCodec must only link the common build-settings target; got: ${xray_image_codec_links}")
endif()
get_target_property(xray_image_codec_interface_links xrImageCodec INTERFACE_LINK_LIBRARIES)
if(xray_image_codec_interface_links AND
    NOT xray_image_codec_interface_links STREQUAL "$<LINK_ONLY:xray_build_settings>")
    message(FATAL_ERROR
        "xrImageCodec static interface may only carry its private build-settings link: ${xray_image_codec_interface_links}")
endif()

# A cross-built executable cannot be exercised without an emulator. Keep the
# host-side source/provenance contract above, but do not require target libpng
# or construct a misleading unrunnable behavior test in this configuration.
if(CMAKE_CROSSCOMPILING AND NOT CMAKE_CROSSCOMPILING_EMULATOR)
    return()
endif()

find_package(Threads REQUIRED)
find_package(PNG 1.6)
if(NOT PNG_FOUND)
    message(WARNING "libpng 1.6 was not found; the test xray.image_codec is not built")
    return()
endif()

add_executable(xray_image_codec_tests ImageCodecTests.cpp)

target_link_libraries(xray_image_codec_tests PRIVATE
    xrImageCodec
    libjpeg_static
    PNG::PNG
    Threads::Threads
)
target_compile_features(xray_image_codec_tests PRIVATE cxx_std_17)

set_target_properties(xray_image_codec_tests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
)

add_test(NAME xray.image_codec COMMAND xray_image_codec_tests)
