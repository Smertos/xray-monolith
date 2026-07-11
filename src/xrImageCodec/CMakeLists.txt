add_library(xrImageCodec STATIC
    ImageCodec.cpp
    ImageCodec.h
    StbImageWrite.cpp
    StbImageWriteAdapter.h
)

xray_apply_target_defaults(xrImageCodec)

target_include_directories(xrImageCodec
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
    PRIVATE
        "${XRAY_SOURCE_DIR}/3rd party/stb"
)

set_source_files_properties(StbImageWrite.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
if(XRAY_COMPILER_FAMILY STREQUAL "mingw" OR XRAY_COMPILER_FAMILY STREQUAL "gcc")
    set_source_files_properties(StbImageWrite.cpp PROPERTIES COMPILE_OPTIONS "-fno-strict-aliasing;-w")
elseif(XRAY_COMPILER_FAMILY STREQUAL "clang")
    set_source_files_properties(StbImageWrite.cpp PROPERTIES COMPILE_OPTIONS "-fno-strict-aliasing;-w")
elseif(XRAY_COMPILER_FAMILY STREQUAL "msvc")
    set_source_files_properties(StbImageWrite.cpp PROPERTIES COMPILE_OPTIONS "/w")
endif()
