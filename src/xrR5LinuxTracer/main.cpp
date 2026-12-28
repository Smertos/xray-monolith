#ifdef XR_MODULES
#include <stdio.h>
#include <string.h>
#include "xrPrelude.h"
#include "macros/vulkan.h"
import std.compat;
import xr.engine.pure;
import xr.engine.pure2;
import xr.r5.pure3;
#endif
#ifndef XR_MODULES
#include "xrPlatformRuntime/PlatformRuntime.h"
#include "R5VulkanCore.h"
#include "SdlPlatformRuntime.h"
#include "SdlVulkanBridge.h"
#endif

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <thread>
#include <vector>

namespace
{
using xray::render::r5::Diagnostic;
using xray::render::r5::DiagnosticSeverity;
using xray::render::r5::FrameWindowState;
using xray::render::r5::Status;
using xray::render::r5::VulkanCore;

constexpr auto SuspendedSleep = std::chrono::milliseconds(16);

constexpr xray::render::r5::VertexPositionColor CubeVertices[] = {
    { { -0.5f, -0.5f, -0.5f }, 0xff0000ffu },
    { { 0.5f, -0.5f, -0.5f }, 0xff00ff00u },
    { { 0.5f, 0.5f, -0.5f }, 0xffff0000u },
    { { -0.5f, 0.5f, -0.5f }, 0xff00ffffu },
    { { -0.5f, -0.5f, 0.5f }, 0xffff00ffu },
    { { 0.5f, -0.5f, 0.5f }, 0xffffff00u },
    { { 0.5f, 0.5f, 0.5f }, 0xffffffffu },
    { { -0.5f, 0.5f, 0.5f }, 0xff0080ffu },
};

constexpr std::uint32_t CubeIndices[] = {
    4, 5, 6, 4, 6, 7,
    1, 0, 3, 1, 3, 2,
    0, 4, 7, 0, 7, 3,
    5, 1, 2, 5, 2, 6,
    3, 7, 6, 3, 6, 2,
    0, 1, 5, 0, 5, 4,
};

constexpr xray::render::r5::Matrix4x4 CubeMvp = { {
    0.299502466f, 0.186412342f, -0.173856118f, 0.0f,
    0.0f, 0.562916513f, 0.175f, 0.0f,
    0.209713884f, -0.266224414f, 0.248292268f, 0.0f,
    0.0f, 0.0f, 0.5f, 1.0f,
} };

constexpr std::uint32_t CubeIndexCount =
    static_cast<std::uint32_t>(sizeof(CubeIndices) / sizeof(CubeIndices[0]));

const xray::render::r5::StaticMeshData CubeMeshData = xray::render::r5::make_static_mesh_data(
    CubeVertices, sizeof(CubeVertices) / sizeof(CubeVertices[0]),
    CubeIndices, sizeof(CubeIndices) / sizeof(CubeIndices[0]));

const char* severity_name(DiagnosticSeverity severity) noexcept
{
    switch (severity)
    {
    case DiagnosticSeverity::Info:
        return "info";
    case DiagnosticSeverity::Warning:
        return "warning";
    case DiagnosticSeverity::Error:
        return "error";
    }
    return "unknown";
}

void diagnostic_callback(const Diagnostic& diagnostic, void*) noexcept
{
    const char* const operation = diagnostic.operation ? diagnostic.operation : "R5 Vulkan";
    const char* const message = diagnostic.message ? diagnostic.message : "";
    const bool validation = std::strcmp(operation, "Vulkan validation") == 0;

    std::fprintf(stderr, "%s severity=%s result=%d operation=%s message=%s\n",
        validation ? "XRAY_R5_TRACER_VALIDATION" : "XRAY_R5_TRACER_DIAGNOSTIC",
        severity_name(diagnostic.severity), static_cast<int>(diagnostic.result), operation, message);
}

FrameWindowState frame_window_state(const xray::platform::PlatformRuntime& runtime) noexcept
{
    const xray::platform::WindowObservedState& observed = runtime.window_state().observed;
    return {
        { observed.pixel_size.width, observed.pixel_size.height },
        observed.minimized,
    };
}

bool surface_suspended(const FrameWindowState& state) noexcept
{
    return state.minimized || state.pixel_extent.width == 0 || state.pixel_extent.height == 0;
}

bool parse_arguments(int argc, char** argv, bool& require_validation) noexcept
{
    require_validation = false;
    if (argc == 1)
        return true;
    if (argc == 2 && std::strcmp(argv[1], "--require-validation") == 0)
    {
        require_validation = true;
        return true;
    }
    return false;
}
} // namespace

int main(int argc, char** argv)
{
    bool require_validation = false;
    if (!parse_arguments(argc, argv, require_validation))
    {
        std::fprintf(stderr, "XRAY_R5_TRACER_ARGUMENT_ERROR usage=xray_r5_linux_tracer [--require-validation]\n");
        return 2;
    }

    auto runtime = xray::platform::create_sdl_platform_runtime();
    if (!runtime)
    {
        std::fprintf(stderr, "XRAY_R5_TRACER_FATAL stage=create_runtime\n");
        return 1;
    }

    xray::platform::WindowCreateDesc window_desc = {};
    window_desc.title = "X-Ray R5 Vulkan Linux Tracer";
    window_desc.width = 1280;
    window_desc.height = 720;
    window_desc.graphics = xray::platform::WindowGraphicsCapability::Vulkan;
    if (!runtime->create_main_window(window_desc))
    {
        std::fprintf(stderr, "XRAY_R5_TRACER_FATAL stage=create_window\n");
        return 1;
    }

    auto surface_provider = xray::platform::create_sdl_r5_vulkan_surface_provider(*runtime);
    if (!surface_provider)
    {
        std::fprintf(stderr, "XRAY_R5_TRACER_FATAL stage=create_surface_provider\n");
        return 1;
    }
    VulkanCore core(*surface_provider, diagnostic_callback, nullptr, nullptr, true);

    int exit_code = 0;
    bool paused = false;
    bool quit_requested = false;

    Status status = core.initialize(frame_window_state(*runtime));
    if (xray::render::r5::is_fatal(status) || core.validation_failed() || core.fatal_failed())
    {
        std::fprintf(stderr, "XRAY_R5_TRACER_FATAL stage=initialize\n");
        exit_code = 1;
    }
    else if (require_validation && !core.validation_enabled())
    {
        std::fprintf(stderr, "XRAY_R5_TRACER_VALIDATION_REQUIRED status=unavailable\n");
        exit_code = 1;
    }

    xray::render::r5::MeshHandle cube_mesh;
    xray::render::r5::WorldPipelineHandle cube_pipeline;
    if (exit_code == 0)
    {
        cube_mesh = core.create_static_mesh(CubeMeshData);
        cube_pipeline = core.bootstrap_world_pipeline();
        if (!xray::render::r5::valid_handle_value(cube_mesh) ||
            !xray::render::r5::valid_handle_value(cube_pipeline) || core.validation_failed() ||
            core.fatal_failed())
        {
            std::fprintf(stderr, "XRAY_R5_TRACER_FATAL stage=create_static_mesh\n");
            exit_code = 1;
        }
        else
        {
            std::fprintf(stderr, "XRAY_R5_TRACER_MESH_CREATED\n");
            std::fprintf(stderr, "XRAY_R5_TRACER_READY validation=%s\n",
                core.validation_enabled() ? "enabled" : "unavailable");
        }
    }

    std::vector<xray::platform::PlatformEvent> events;
    while (exit_code == 0 && !quit_requested)
    {
        runtime->drain_events(events);
        for (const xray::platform::PlatformEvent& event : events)
        {
            if (event.type == xray::platform::PlatformEventType::QuitRequested)
            {
                quit_requested = true;
                break;
            }
        }

        if (quit_requested)
        {
            std::fprintf(stderr, "XRAY_R5_TRACER_QUIT\n");
            break;
        }

        const FrameWindowState window_state = frame_window_state(*runtime);
        const bool suspended = surface_suspended(window_state);
        if (suspended && !paused)
        {
            std::fprintf(stderr, "XRAY_R5_TRACER_MINIMIZED_PAUSE\n");
            paused = true;
        }
        else if (!suspended && paused)
        {
            std::fprintf(stderr, "XRAY_R5_TRACER_MINIMIZED_RESUME\n");
            paused = false;
        }

        status = core.begin_frame(window_state);
        if (xray::render::r5::is_fatal(status) || core.validation_failed() || core.fatal_failed())
        {
            std::fprintf(stderr, "XRAY_R5_TRACER_FATAL stage=begin_frame\n");
            exit_code = 1;
            break;
        }
        if (status == Status::Skipped)
        {
            std::this_thread::sleep_for(SuspendedSleep);
            continue;
        }
        if (status == Status::SwapchainRecreated)
            continue;

        const xray::render::r5::IndexedDraw draw = {
            cube_mesh,
            CubeMvp,
            0,
            CubeIndexCount,
            0,
            cube_pipeline,
        };
        if (!core.record_indexed_draw(draw) || core.validation_failed() || core.fatal_failed())
        {
            std::fprintf(stderr, "XRAY_R5_TRACER_FATAL stage=record_indexed_draw\n");
            exit_code = 1;
            break;
        }
        std::fprintf(stderr, "XRAY_R5_TRACER_DRAW_RECORDED\n");

        status = core.end_frame();
        if (xray::render::r5::is_fatal(status) || core.validation_failed() || core.fatal_failed())
        {
            std::fprintf(stderr, "XRAY_R5_TRACER_FATAL stage=end_frame\n");
            exit_code = 1;
            break;
        }
        if (status == Status::Skipped)
        {
            std::this_thread::sleep_for(SuspendedSleep);
            continue;
        }
        if (status == Status::SwapchainRecreated)
            continue;
        std::fprintf(stderr, "XRAY_R5_TRACER_FRAME_DRAWN\n");
    }

    if (xray::render::r5::valid_handle_value(cube_mesh))
    {
        if (!core.destroy_mesh(cube_mesh) || core.validation_failed() || core.fatal_failed())
        {
            std::fprintf(stderr, "XRAY_R5_TRACER_FATAL stage=destroy_mesh\n");
            exit_code = 1;
        }
        else
        {
            std::fprintf(stderr, "XRAY_R5_TRACER_MESH_DESTROYED\n");
        }
    }

    core.shutdown();
    if (core.validation_failed())
    {
        std::fprintf(stderr, "XRAY_R5_TRACER_VALIDATION_FAILED\n");
        exit_code = 1;
    }
    if (core.fatal_failed())
        exit_code = 1;
    if (core.shutdown_failed())
    {
        std::fprintf(stderr, "XRAY_R5_TRACER_SHUTDOWN_FAILED\n");
        exit_code = 1;
    }
    if (exit_code == 0)
        std::fprintf(stderr, "XRAY_R5_TRACER_CLEAN_SHUTDOWN\n");

    return exit_code;
}
