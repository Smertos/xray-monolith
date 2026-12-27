xray_collect_vcxproj_sources(ode_sources
    "${CMAKE_CURRENT_SOURCE_DIR}/default.vcxproj"
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

add_library(ode STATIC ${ode_sources})

xray_apply_target_defaults(ode)

target_compile_definitions(ode
    PUBLIC
        dSINGLE
    PRIVATE
        dNODEBUG
)

if(XRAY_BUILD_WINDOWS_DX11)
    target_compile_definitions(ode PRIVATE MSVC)
endif()

target_include_directories(ode
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/../../../include"
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/../../../ode/src"
)

set(_ode_source_dir "${CMAKE_CURRENT_SOURCE_DIR}/../../../ode/src")
cmake_path(NORMAL_PATH _ode_source_dir)
# tests/memory_regressions replaces the object of step.cpp.
xray_target_unity(ode 0 SKIP
    "${_ode_source_dir}/joint.cpp"
    "${_ode_source_dir}/step.cpp"
    "${_ode_source_dir}/util.cpp"
)
