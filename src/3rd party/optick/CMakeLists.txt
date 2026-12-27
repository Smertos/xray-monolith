xray_collect_vcxproj_sources(OptickCore_sources
    "${CMAKE_CURRENT_SOURCE_DIR}/optick.vcxproj"
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

add_library(OptickCore STATIC ${OptickCore_sources})

xray_apply_target_defaults(OptickCore)

target_compile_definitions(OptickCore
    PRIVATE
        OPTICK_ENABLE_GPU=0
        OPTICK_ENABLE_GPU_D3D12=0
        OPTICK_ENABLE_GPU_VULKAN=0
        OPTICK_ENABLE_TRACING=0
        _DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR
)

target_include_directories(OptickCore
    PUBLIC
        "${XRAY_SOURCE_DIR}/3rd party/optick-git/src"
)

if(WIN32)
    target_link_libraries(OptickCore PUBLIC ws2_32 dbghelp psapi)
endif()

set_target_properties(OptickCore PROPERTIES EXCLUDE_FROM_ALL TRUE)
