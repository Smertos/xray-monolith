#include "xrPlatformRuntime/PlatformRuntime.h"
#include "R5VulkanCore.h"
#include "SdlPlatformRuntime.h"
#include "SdlVulkanBridge.h"

#include <charconv>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <system_error>
#include <thread>
#include <vector>

namespace
{
using xray::render::r5::Diagnostic;
using xray::render::r5::DiagnosticSeverity;
using xray::render::r5::FrameWindowState;
using xray::render::r5::Status;
using xray::render::r5::VulkanCore;

constexpr char const* TracerName = "XRayR5MinGWTracer";
constexpr std::uint64_t MaxFrames = std::numeric_limits<std::uint32_t>::max();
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

struct Arguments
{
    bool bounded = false;
    std::uint64_t frames = 0;
};

bool parse_arguments(int argc, char** argv, Arguments& arguments) noexcept
{
    if (argc == 1)
        return true;

    if (argc != 3 || std::strcmp(argv[1], "--frames") != 0)
        return false;

    std::uint64_t frames = 0;
    char const* const first = argv[2];
    char const* const last = first + std::strlen(first);
    if (first == last)
        return false;

    const std::from_chars_result result = std::from_chars(first, last, frames);
    if (result.ec != std::errc{} || result.ptr != last || frames == 0 || frames > MaxFrames)
        return false;

    arguments.bounded = true;
    arguments.frames = frames;
    return true;
}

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
        validation ? "XRAY_R5_MINGW_TRACER_VALIDATION" : "XRAY_R5_MINGW_TRACER_DIAGNOSTIC",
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

bool quit_requested(xray::platform::PlatformRuntime& runtime,
    std::vector<xray::platform::PlatformEvent>& events)
{
    runtime.drain_events(events);
    for (const xray::platform::PlatformEvent& event : events)
    {
        if (event.type == xray::platform::PlatformEventType::QuitRequested)
            return true;
    }
    return false;
}

void fatal_marker(char const* stage) noexcept
{
    std::fprintf(stderr, "XRAY_R5_MINGW_TRACER_FATAL stage=%s\n", stage);
}

int run_tracer(const Arguments& arguments, std::uint64_t& completed_frames, char const*& failure_stage)
{
    failure_stage = "create_runtime";
    std::unique_ptr<xray::platform::PlatformRuntime> runtime =
        xray::platform::create_sdl_platform_runtime();
    if (!runtime)
        return 1;

    xray::platform::WindowCreateDesc window_desc = {};
    window_desc.title = "X-Ray R5 MinGW Vulkan Tracer";
    window_desc.width = 1280;
    window_desc.height = 720;
    window_desc.graphics = xray::platform::WindowGraphicsCapability::Vulkan;

    failure_stage = "create_window";
    if (!runtime->create_main_window(window_desc))
        return 1;

    failure_stage = "create_surface_provider";
    std::unique_ptr<xray::render::r5::VulkanSurfaceProvider> surface_provider =
        xray::platform::create_sdl_r5_vulkan_surface_provider(*runtime);
    if (!surface_provider)
        return 1;

    VulkanCore core(*surface_provider, diagnostic_callback, nullptr, nullptr, true);
    failure_stage = "initialize";
    Status status = core.initialize(frame_window_state(*runtime));
    int exit_code = 0;
    if (xray::render::r5::is_fatal(status) || core.validation_failed() || core.fatal_failed())
        exit_code = 1;

    xray::render::r5::MeshHandle cube_mesh;
    xray::render::r5::WorldPipelineHandle cube_pipeline;
    if (exit_code == 0)
    {
        failure_stage = "create_static_mesh";
        cube_mesh = core.create_static_mesh(CubeMeshData);
        cube_pipeline = core.bootstrap_world_pipeline();
        if (!xray::render::r5::valid_handle_value(cube_mesh) ||
            !xray::render::r5::valid_handle_value(cube_pipeline) || core.validation_failed() ||
            core.fatal_failed())
        {
            exit_code = 1;
        }
        else
        {
            std::fprintf(stderr, "XRAY_R5_MINGW_TRACER_MESH_CREATED\n");
            std::fprintf(stderr, "XRAY_R5_MINGW_TRACER_READY validation=%s\n",
                core.validation_enabled() ? "enabled" : "unavailable");
        }
    }

    bool bounded_run_interrupted = false;
    bool paused = false;
    std::vector<xray::platform::PlatformEvent> events;
    while (exit_code == 0 && (!arguments.bounded || completed_frames < arguments.frames))
    {
        failure_stage = "drain_events";
        if (quit_requested(*runtime, events))
        {
            std::fprintf(stderr, "XRAY_R5_MINGW_TRACER_QUIT\n");
            bounded_run_interrupted = arguments.bounded && completed_frames < arguments.frames;
            break;
        }

        const FrameWindowState window_state = frame_window_state(*runtime);
        const bool suspended = surface_suspended(window_state);
        if (suspended && !paused)
        {
            std::fprintf(stderr, "XRAY_R5_MINGW_TRACER_SUSPENDED_PAUSE\n");
            paused = true;
        }
        else if (!suspended && paused)
        {
            std::fprintf(stderr, "XRAY_R5_MINGW_TRACER_SUSPENDED_RESUME\n");
            paused = false;
        }

        failure_stage = "begin_frame";
        status = core.begin_frame(window_state);
        if (xray::render::r5::is_fatal(status) || core.validation_failed() || core.fatal_failed())
        {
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
        failure_stage = "record_indexed_draw";
        if (!core.record_indexed_draw(draw) || core.validation_failed() || core.fatal_failed())
        {
            exit_code = 1;
            break;
        }
        std::fprintf(stderr, "XRAY_R5_MINGW_TRACER_DRAW_RECORDED\n");

        failure_stage = "end_frame";
        status = core.end_frame();
        if (xray::render::r5::is_fatal(status) || core.validation_failed() || core.fatal_failed())
        {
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
        ++completed_frames;
        std::fprintf(stderr, "XRAY_R5_MINGW_TRACER_FRAME_DRAWN index=%llu\n",
            static_cast<unsigned long long>(completed_frames));
        std::fprintf(stderr, "XRAY_R5_MINGW_TRACER_FRAME index=%llu\n",
            static_cast<unsigned long long>(completed_frames));
    }

    if (bounded_run_interrupted && exit_code == 0)
    {
        failure_stage = "frame_bound_interrupted";
        exit_code = 1;
    }

    if (xray::render::r5::valid_handle_value(cube_mesh))
    {
        char const* const prior_failure_stage = failure_stage;
        failure_stage = "destroy_mesh";
        if (!core.destroy_mesh(cube_mesh) || core.validation_failed() || core.fatal_failed())
        {
            exit_code = 1;
        }
        else
        {
            failure_stage = prior_failure_stage;
            std::fprintf(stderr, "XRAY_R5_MINGW_TRACER_MESH_DESTROYED\n");
        }
    }

    const bool validation_failed = core.validation_failed();
    const bool fatal_failed = core.fatal_failed();
    core.shutdown();
    if ((!validation_failed && core.validation_failed()) || (!fatal_failed && core.fatal_failed()) ||
        core.shutdown_failed())
    {
        failure_stage = "shutdown";
    }
    if (validation_failed || core.validation_failed())
    {
        std::fprintf(stderr, "XRAY_R5_MINGW_TRACER_VALIDATION_FAILED\n");
        exit_code = 1;
    }
    if (fatal_failed || core.fatal_failed())
        exit_code = 1;
    if (core.shutdown_failed())
    {
        std::fprintf(stderr, "XRAY_R5_MINGW_TRACER_SHUTDOWN_FAILED\n");
        exit_code = 1;
    }

    return exit_code;
}
} // namespace

int main(int argc, char** argv)
{
    Arguments arguments;
    if (!parse_arguments(argc, argv, arguments))
    {
        std::fprintf(stderr,
            "XRAY_R5_MINGW_TRACER_ARGUMENT_ERROR usage=%s [--frames positive-integer]\n", TracerName);
        return 2;
    }

    std::uint64_t completed_frames = 0;
    char const* failure_stage = "startup";
    int exit_code = 1;
    try
    {
        exit_code = run_tracer(arguments, completed_frames, failure_stage);
    }
    catch (...)
    {
        exit_code = 1;
    }

    if (exit_code != 0)
    {
        fatal_marker(failure_stage);
        return exit_code;
    }

    std::fprintf(stderr, "XRAY_R5_MINGW_TRACER_CLEAN_SHUTDOWN frames=%llu\n",
        static_cast<unsigned long long>(completed_frames));
    return 0;
}
