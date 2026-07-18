add_executable(xray_r5_linux_tracer
    main.cpp
)

xray_apply_target_defaults(xray_r5_linux_tracer)

target_link_libraries(xray_r5_linux_tracer
    PRIVATE
        xrRenderPC_R5Core
        xrSdlPlatformRuntime
)
