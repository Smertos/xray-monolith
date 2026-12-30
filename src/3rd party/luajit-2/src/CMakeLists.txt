xray_collect_vcxproj_sources(lua51_sources
    "${CMAKE_CURRENT_SOURCE_DIR}/luajit.vcxproj"
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

if(XRAY_BUILD_NATIVE_LINUX)
    list(REMOVE_ITEM lua51_sources "${CMAKE_CURRENT_SOURCE_DIR}/xr_alloc.c")
endif()

if(NOT CMAKE_CROSSCOMPILING AND NOT MSVC)
    set(XRAY_HOST_CC "${CMAKE_C_COMPILER}" CACHE FILEPATH "C compiler for the LuaJIT build tools.")
endif()
find_program(XRAY_HOST_CC NAMES cc gcc clang REQUIRED)

set(lua51_generated_dir "${CMAKE_CURRENT_BINARY_DIR}/generated")
set(lua51_generated_host_dir "${lua51_generated_dir}/host")
set(lua51_jit_dir "${lua51_generated_dir}/jit")
set(lua51_minilua "${lua51_generated_host_dir}/minilua")
set(lua51_buildvm_arch "${lua51_generated_host_dir}/buildvm_arch.h")
set(lua51_buildvm "${lua51_generated_host_dir}/buildvm")
set(lua51_vm_obj "${lua51_generated_dir}/lj_vm.o")
set(lua51_vm_asm "${lua51_generated_dir}/lj_vm.S")
set(lua51_dynasm "${CMAKE_CURRENT_SOURCE_DIR}/../dynasm/dynasm.lua")

if(XRAY_BUILD_NATIVE_LINUX)
    set(lua51_vm_generation_commands
        COMMAND "${lua51_buildvm}" -m elfasm -o "${lua51_vm_asm}"
        COMMAND "${XRAY_HOST_CC}" -c -x assembler -o "${lua51_vm_obj}" "${lua51_vm_asm}"
    )
else()
    set(lua51_vm_generation_commands
        COMMAND "${lua51_buildvm}" -m peobj -o "${lua51_vm_obj}"
    )
endif()

set(lua51_lib_sources_for_buildvm
    "${CMAKE_CURRENT_SOURCE_DIR}/lib_base.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/lib_math.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/lib_bit.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/lib_string.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/lib_table.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/lib_io.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/lib_os.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/lib_package.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/lib_debug.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/lib_jit.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/lib_ffi.c"
)
if(XRAY_BUILD_NATIVE_LINUX)
    set(lua51_target_defines
        -DLUAJIT_TARGET=LUAJIT_ARCH_X64
        -DLUAJIT_OS=LUAJIT_OS_LINUX
    )
    set(lua51_dynasm_platform_defines -D JIT -D FFI -D P64)
else()
    set(lua51_target_defines
        -DLUAJIT_TARGET=LUAJIT_ARCH_X64
        -DLUAJIT_OS=LUAJIT_OS_WINDOWS
    )
    set(lua51_dynasm_platform_defines -D WIN -D JIT -D FFI -D P64)
endif()

# The two tools run for less than a second, so optimizing them costs more time
# than it saves.
add_custom_command(
    OUTPUT "${lua51_minilua}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${lua51_generated_host_dir}"
    COMMAND "${XRAY_HOST_CC}" -O0 -D_CRT_SECURE_NO_DEPRECATE
            "${CMAKE_CURRENT_SOURCE_DIR}/host/minilua.c"
            -lm
            -o "${lua51_minilua}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/host/minilua.c"
    VERBATIM
)

add_custom_command(
    OUTPUT "${lua51_buildvm_arch}"
    COMMAND "${lua51_minilua}" "${lua51_dynasm}" -LN ${lua51_dynasm_platform_defines}
            -o "${lua51_buildvm_arch}"
            "${CMAKE_CURRENT_SOURCE_DIR}/vm_x86.dasc"
    DEPENDS
        "${lua51_minilua}"
        "${lua51_dynasm}"
        "${CMAKE_CURRENT_SOURCE_DIR}/vm_x86.dasc"
    VERBATIM
)

add_custom_command(
    OUTPUT "${lua51_buildvm}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${lua51_generated_host_dir}"
    COMMAND "${XRAY_HOST_CC}" -O0
            ${lua51_target_defines}
            -I "${lua51_generated_host_dir}"
            -I "${CMAKE_CURRENT_SOURCE_DIR}"
            -I "${CMAKE_CURRENT_SOURCE_DIR}/../dynasm"
            "${CMAKE_CURRENT_SOURCE_DIR}/host/buildvm.c"
            "${CMAKE_CURRENT_SOURCE_DIR}/host/buildvm_peobj.c"
            "${CMAKE_CURRENT_SOURCE_DIR}/host/buildvm_lib.c"
            "${CMAKE_CURRENT_SOURCE_DIR}/host/buildvm_asm.c"
            "${CMAKE_CURRENT_SOURCE_DIR}/host/buildvm_fold.c"
            -o "${lua51_buildvm}"
    DEPENDS
        "${lua51_buildvm_arch}"
        "${CMAKE_CURRENT_SOURCE_DIR}/host/buildvm.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/host/buildvm_peobj.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/host/buildvm_lib.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/host/buildvm_asm.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/host/buildvm_fold.c"
    VERBATIM
)

add_custom_command(
    OUTPUT
        "${lua51_vm_obj}"
        "${lua51_generated_dir}/lj_bcdef.h"
        "${lua51_generated_dir}/lj_ffdef.h"
        "${lua51_generated_dir}/lj_libdef.h"
        "${lua51_generated_dir}/lj_recdef.h"
        "${lua51_generated_dir}/lj_folddef.h"
        "${lua51_jit_dir}/vmdef.lua"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${lua51_generated_dir}" "${lua51_jit_dir}"
    ${lua51_vm_generation_commands}
    COMMAND "${lua51_buildvm}" -m bcdef -o "${lua51_generated_dir}/lj_bcdef.h" ${lua51_lib_sources_for_buildvm}
    COMMAND "${lua51_buildvm}" -m ffdef -o "${lua51_generated_dir}/lj_ffdef.h" ${lua51_lib_sources_for_buildvm}
    COMMAND "${lua51_buildvm}" -m libdef -o "${lua51_generated_dir}/lj_libdef.h" ${lua51_lib_sources_for_buildvm}
    COMMAND "${lua51_buildvm}" -m recdef -o "${lua51_generated_dir}/lj_recdef.h" ${lua51_lib_sources_for_buildvm}
    COMMAND "${lua51_buildvm}" -m vmdef -o "${lua51_jit_dir}/vmdef.lua" ${lua51_lib_sources_for_buildvm}
    COMMAND "${lua51_buildvm}" -m folddef -o "${lua51_generated_dir}/lj_folddef.h" "${CMAKE_CURRENT_SOURCE_DIR}/lj_opt_fold.c"
    DEPENDS
        "${lua51_buildvm}"
        ${lua51_lib_sources_for_buildvm}
        "${CMAKE_CURRENT_SOURCE_DIR}/lj_opt_fold.c"
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    VERBATIM
)

set_source_files_properties("${lua51_vm_obj}" PROPERTIES
    EXTERNAL_OBJECT TRUE
    GENERATED TRUE
)

add_library(lua51 STATIC
    ${lua51_sources}
    "${lua51_vm_obj}"
)

xray_apply_target_defaults(lua51)
# Lua reports errors by unwinding through C++ functions. With link-time
# optimization, GCC takes this C code as code that never throws. Then the caller
# has no way to unwind, and a script error ends the game.
set_target_properties(lua51 PROPERTIES INTERPROCEDURAL_OPTIMIZATION OFF)
set_target_properties(lua51 PROPERTIES OUTPUT_NAME lua51)

target_compile_definitions(lua51
    PRIVATE
        _CRT_SECURE_NO_DEPRECATE
)

target_include_directories(lua51
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${lua51_generated_dir}"
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/host"
        "${lua51_generated_host_dir}"
)

# lj_alloc.c defines _GNU_SOURCE, which changes what strtoul accepts in lib_base.c.
xray_target_unity(lua51 0 SKIP lj_alloc.c)
