# Windows x64 with Clang, LLD and the sysroot that toolchain/windows/build.py makes.
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_VERSION 10.0)
set(CMAKE_SYSTEM_PROCESSOR AMD64)

get_filename_component(XRAY_WINDOWS_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../_build/windows" ABSOLUTE)
if(NOT EXISTS "${XRAY_WINDOWS_ROOT}/sysroot/xray-windows.cfg")
    message(FATAL_ERROR "The Windows sysroot is missing. Run toolchain/windows/build.py.")
endif()

set(CMAKE_C_COMPILER clang)
set(CMAKE_CXX_COMPILER clang++)
set(CMAKE_RC_COMPILER llvm-rc)
set(CMAKE_C_FLAGS_INIT "\"--config=${XRAY_WINDOWS_ROOT}/sysroot/xray-windows.cfg\"")
set(CMAKE_CXX_FLAGS_INIT "${CMAKE_C_FLAGS_INIT}")

# The configuration file names every library. CMake would add MinGW's list.
set(CMAKE_C_STANDARD_LIBRARIES "" CACHE STRING "")
set(CMAKE_CXX_STANDARD_LIBRARIES "" CACHE STRING "")

# CTest runs the programs under Wine.
set(CMAKE_CROSSCOMPILING_EMULATOR wine)

# Never find the host's headers and libraries.
set(CMAKE_FIND_ROOT_PATH "${XRAY_WINDOWS_ROOT}/sysroot")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
