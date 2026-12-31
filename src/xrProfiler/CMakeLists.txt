add_library(xrProfiler STATIC FrameHistory.cpp FrameHistory.h GpuClock.cpp GpuClock.h ProcessorCores.cpp ProcessorCores.h Profiler.cpp Profiler.h)
xray_apply_target_defaults(xrProfiler)

if(XRAY_ENABLE_TRACY)
    set(_tracy_dir "${XRAY_SOURCE_DIR}/3rd party/tracy")
    add_library(xray_tracy STATIC "${_tracy_dir}/TracyClient.cpp")
    xray_apply_target_defaults(xray_tracy)
    target_include_directories(xray_tracy SYSTEM PUBLIC "${_tracy_dir}")
    target_compile_definitions(xray_tracy PUBLIC
        TRACY_ENABLE
        # Collects nothing until a program connects, and only from this computer.
        TRACY_ON_DEMAND
        TRACY_ONLY_LOCALHOST
        TRACY_NO_BROADCAST
        # Starts when Profiler.cpp says so. It measures the clock for 0.2 seconds.
        TRACY_DELAYED_INIT
        TRACY_MANUAL_LIFETIME
        # Would replace the engine's own handlers, which write the stack to the log.
        TRACY_NO_CRASH_HANDLER
        # Need privileges, a thread each, and the debug symbols of the game.
        TRACY_NO_SYSTEM_TRACING
        TRACY_NO_CALLSTACK
        TRACY_NO_CODE_TRANSFER
        TRACY_NO_VSYNC_CAPTURE
        # Has another thread, for screenshots.
        TRACY_NO_FRAME_IMAGE
        # Without this, Tracy ends the game on a computer whose CPU has no
        # constant clock.
        TRACY_TIMER_FALLBACK
    )
    find_package(Threads REQUIRED)
    target_link_libraries(xray_tracy PUBLIC Threads::Threads ${CMAKE_DL_LIBS})
    target_link_libraries(xrProfiler PRIVATE xray_tracy)
endif()
