cmake_minimum_required(VERSION 3.24)

project(xra137 LANGUAGES C CXX)

set(XRA137_IDENTITY_VENDOR_DIR "${CMAKE_CURRENT_SOURCE_DIR}/vendor")

# These targets are deliberately not linked to either current tool.  Future
# identity code can opt in by linking xra137_identity_dependencies.
add_library(xra137_ryu_d2s STATIC EXCLUDE_FROM_ALL
    "${XRA137_IDENTITY_VENDOR_DIR}/ryu/ryu/d2s.c"
)

target_include_directories(xra137_ryu_d2s
    PUBLIC
        "${XRA137_IDENTITY_VENDOR_DIR}/ryu"
)

set_target_properties(xra137_ryu_d2s PROPERTIES
    C_STANDARD 99
    C_STANDARD_REQUIRED YES
    C_EXTENSIONS OFF
)

add_library(xra137_identity_dependencies INTERFACE)

target_compile_features(xra137_identity_dependencies
    INTERFACE
        cxx_std_17
)

target_include_directories(xra137_identity_dependencies
    INTERFACE
        "${XRA137_IDENTITY_VENDOR_DIR}/fast-float"
        "${XRA137_IDENTITY_VENDOR_DIR}/nlohmann-json/include"
        "${XRA137_IDENTITY_VENDOR_DIR}/picosha2"
        "${XRA137_IDENTITY_VENDOR_DIR}/ryu"
)

target_link_libraries(xra137_identity_dependencies
    INTERFACE
        xra137_ryu_d2s
)

add_library(xra137_json_number_shadow STATIC
    src/json_number_shadow.cpp
)

target_compile_features(xra137_json_number_shadow PUBLIC cxx_std_17)
set_target_properties(xra137_json_number_shadow PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS OFF
)

target_include_directories(xra137_json_number_shadow
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
)

target_link_libraries(xra137_json_number_shadow
    PRIVATE
        xra137_identity_dependencies
)

add_library(xra137_identity STATIC
    src/utf8.cpp
    src/sha256.cpp
    src/jcs_number.cpp
    src/jcs_value.cpp
    src/jcs_writer.cpp
    src/vocabulary.cpp
)

target_compile_features(xra137_identity PUBLIC cxx_std_17)
set_target_properties(xra137_identity PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS OFF
)

target_include_directories(xra137_identity
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
)

target_link_libraries(xra137_identity
    PRIVATE
        xra137_identity_dependencies
)

add_library(xra137_json_sax STATIC
    src/json_sax_parser.cpp
)

target_compile_features(xra137_json_sax PUBLIC cxx_std_17)
set_target_properties(xra137_json_sax PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS OFF
)

target_include_directories(xra137_json_sax
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
)

target_link_libraries(xra137_json_sax
    PUBLIC
        xra137_identity
        xra137_json_number_shadow
    PRIVATE
        xra137_identity_dependencies
)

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
