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
        MSVC
)

target_include_directories(ode
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/../../../include"
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/../../../ode/src"
)
