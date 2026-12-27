xray_collect_vcxproj_sources(xrParticles_sources
    "${CMAKE_CURRENT_SOURCE_DIR}/xrParticles.vcxproj"
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

add_library(xrParticles STATIC ${xrParticles_sources})

xray_apply_target_defaults(xrParticles)
xray_target_windows_library_definitions(xrParticles XR_PARTICLES_EXPORTS FALSE)
xray_target_pch(xrParticles "${CMAKE_CURRENT_SOURCE_DIR}/stdafx.h" "${CMAKE_CURRENT_SOURCE_DIR}/stdafx.cpp")

target_include_directories(xrParticles
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${XRAY_SOURCE_DIR}/xrCore"
        "${XRAY_SOURCE_DIR}/xrCPU_Pipe"
)

target_link_libraries(xrParticles
    PUBLIC
        xrCore
        xrCPU_Pipe
)

xray_target_unity(xrParticles 0 PREFIX_HEADER "${CMAKE_CURRENT_SOURCE_DIR}/stdafx.h")
xray_target_core_pch(xrParticles)
