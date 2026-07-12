cmake_minimum_required(VERSION 3.24)

project(xra137 LANGUAGES CXX)

file(REAL_PATH "${CMAKE_CURRENT_SOURCE_DIR}/../.." XRA137_REPOSITORY_ROOT)
file(REAL_PATH "${XRA137_REPOSITORY_ROOT}/_build/xra137" XRA137_ALLOWED_BUILD_ROOT)
file(REAL_PATH "${CMAKE_BINARY_DIR}" XRA137_BINARY_ROOT)
file(RELATIVE_PATH XRA137_BUILD_ROOT_RELATIVE_PATH "${XRA137_ALLOWED_BUILD_ROOT}" "${XRA137_BINARY_ROOT}")

if(XRA137_BUILD_ROOT_RELATIVE_PATH STREQUAL "" OR
   XRA137_BUILD_ROOT_RELATIVE_PATH MATCHES "^\\.\\.(/|$)" OR
   IS_ABSOLUTE "${XRA137_BUILD_ROOT_RELATIVE_PATH}")
    message(FATAL_ERROR
        "xra137 build directory must be a strict child of ${XRA137_ALLOWED_BUILD_ROOT}; got ${XRA137_BINARY_ROOT}")
endif()

add_executable(xra137_scanner
    src/scanner_main.cpp
)

target_compile_features(xra137_scanner PRIVATE cxx_std_17)
set_target_properties(xra137_scanner PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS OFF
)

add_executable(xra137_dxc_harness
    src/dxc_harness_main.cpp
)

target_compile_features(xra137_dxc_harness PRIVATE cxx_std_17)
set_target_properties(xra137_dxc_harness PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS OFF
)
