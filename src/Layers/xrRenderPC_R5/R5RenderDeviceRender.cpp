#include "../../xrEngine/stdafx.h"
#include "R5RenderDeviceRender.h"

#include "R5Benchmark.h"
#include "R5CaptureWriter.h"
#include "R5RenderFactory.h"
#include "R5RenderInterface.h"
#include "R5LightingShaderCorpus.h"
#include "R5RenderGraphRuntime.h"
#include "R5RenderGraphShaderCompiler.h"
#include "R5RenderGraphVfs.h"
#include "R5ShaderRuntime.h"
#include "R5RenderTarget.h"
#include "R5SavePicture.h"
#include "R5SunCascades.h"
#include "R5UIRender.h"
#include "R5UIState.h"
#include "R5VulkanCore.h"
#include "../../Include/xrAPI/xrAPI.h"
#include "../../Include/xrRender/DebugRender.h"
#include "../../xrEngine/Platform/SdlVulkanBridge.h"
#include "../../xrEngine/XR_IOConsole.h"
#include "../../xrEngine/IGame_Level.h"
#include "../../xrEngine/IGame_Persistent.h"
#include "../../xrEngine/x_ray.h"
#include "../../xrEngine/GameFont.h"
#include "../../xrImageCodec/ImageCodec.h"
#include "../../xrProfiler/FrameHistory.h"
#include "../../xrProfiler/Profiler.h"
#include "../../xrPlatformRuntime/PlatformRuntime.h"
#include "../xrRender/xrRender_console.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <exception>
#include <limits>
#include <string>
#include <system_error>
#include <thread>
#include <unordered_set>
#include <utility>
#include <vector>

extern bool IsMainMenuActive(); // IGame_Persistent.cpp
extern ENGINE_API BOOL g_bRendering;
extern int ps_r5_late_input;
extern int ps_r5_pass_times;
extern int ps_r5_render_scale;
extern int ps_r5_map_filters;
void _InitializeFont(CGameFont*& font, LPCSTR section, u32 flags); // x_ray.cpp

namespace
{
using xray::render::r5::Diagnostic;
using xray::render::r5::DiagnosticSeverity;
using xray::render::r5::FrameWindowState;
using xray::render::r5::PixelExtent;
using xray::render::r5::Status;
using xray::render::r5::VulkanCore;

constexpr std::string_view BootstrapRenderGraph =
    "r5/rendergraphs/bootstrap.json";
constexpr std::string_view GameplayRenderGraph =
    "r5/rendergraphs/gameplay.json";

bool stage_render_graph_layout(void* context,
    const xray::render::r5::R5RenderGraphLayoutPlan& layout,
    const xray::render::r5::R5RenderGraphResourcePlan& resources,
    const xray::render::r5::R5RenderGraphSynchronizationPlan& synchronization,
    const xray::render::r5::R5RenderGraphRenderingPlan& rendering,
    std::string& diagnostics)
{
    auto* core = static_cast<VulkanCore*>(context);
    return core && core->stage_render_graph_layout(
        layout, resources, synchronization, rendering, diagnostics);
}

bool publish_render_graph_layout(void* context, std::string& diagnostics)
{
    auto* core = static_cast<VulkanCore*>(context);
    return core &&
        core->publish_render_graph_layout_at_frame_boundary(diagnostics);
}

bool publish_render_graph_layout_and_keep_active(void* context, std::string& diagnostics)
{
    auto* core = static_cast<VulkanCore*>(context);
    return core &&
        core->publish_render_graph_layout_at_frame_boundary(diagnostics, true);
}

bool switch_to_kept_render_graph(void* context)
{
    auto* core = static_cast<VulkanCore*>(context);
    return core && core->switch_to_kept_render_graph();
}

bool stage_render_graph_pipelines(void* context,
    const xray::render::r5::R5RenderGraphRenderingPlan& rendering,
    std::string& diagnostics)
{
    auto* core = static_cast<VulkanCore*>(context);
    return core && core->stage_render_graph_pipeline_reload(
        rendering, diagnostics);
}

bool publish_render_graph_pipelines(void* context, std::string& diagnostics)
{
    auto* core = static_cast<VulkanCore*>(context);
    return core &&
        core->publish_render_graph_pipeline_reload_at_frame_boundary(
            diagnostics);
}

class R5DebugRender final : public IDebugRender
{
public:
    void Render() override {}
    void add_lines(const Fvector*, const u32&, const u16*, const u32&, const u32&, bool) override {}
    void NextSceneMode() override {}
    void ZEnable(bool) override {}
    void OnFrameEnd() override {}
    void SetShader(const debug_shader&) override {}
    void CacheSetXformWorld(const Fmatrix&) override {}
    void CacheSetCullMode(CullMode) override {}
    void SetAmbient(u32) override {}
    void SetDebugShader(dbgShaderHandle handle) override
    {
        R_ASSERT2(handle < dbgShaderCount, "Invalid R5 debug shader handle");
    }
    void DestroyDebugShader(dbgShaderHandle handle) override
    {
        R_ASSERT2(handle < dbgShaderCount, "Invalid R5 debug shader handle");
    }
    void dbg_DrawTRI(Fmatrix&, Fvector&, Fvector&, Fvector&, u32) override {}
};

void log_diagnostic(const Diagnostic& diagnostic, void*) noexcept
{
    const char* marker = diagnostic.severity == DiagnosticSeverity::Info ? "*" : "!";
    const char* operation = diagnostic.operation ? diagnostic.operation : "R5 Vulkan";
    const char* message = diagnostic.message ? diagnostic.message : "(no message)";

    if (diagnostic.result == VK_SUCCESS)
        Msg("%s R5 Vulkan %s: %s", marker, operation, message);
    else
        Msg("%s R5 Vulkan %s: %s (VkResult %d)", marker, operation, message, static_cast<int>(diagnostic.result));
}

std::string census_diagnostic_summary(std::string_view diagnostics)
{
    std::size_t begin = diagnostics.find("error:");
    if (begin == std::string_view::npos)
        begin = 0;
    else
    {
        const std::size_t line_begin = diagnostics.rfind('\n', begin);
        begin = line_begin == std::string_view::npos ? 0 : line_begin + 1;
    }

    std::size_t end = diagnostics.find('\n', begin);
    if (end == std::string_view::npos)
        end = diagnostics.size();
    if (end > begin && diagnostics[end - 1] == '\r')
        --end;
    return std::string(diagnostics.substr(begin, end - begin));
}

struct ReloadChangeCounts
{
    std::size_t sources = 0;
    std::size_t families = 0;
};

ReloadChangeCounts reload_change_counts(
    const xray::render::r5::R5LoadedRenderGraph* active,
    const xray::render::r5::R5LoadedRenderGraph* candidate)
{
    ReloadChangeCounts result;
    if (!candidate)
        return result;
    std::unordered_set<std::string> changed_sources;
    for (const auto& artifact : candidate->shader_artifacts)
    {
        const xray::render::r5::R5RenderGraphShaderArtifact* previous = nullptr;
        if (active)
        {
            const auto found = std::ranges::find(active->shader_artifacts,
                artifact.node_id,
                &xray::render::r5::R5RenderGraphShaderArtifact::node_id);
            if (found != active->shader_artifacts.end())
                previous = &*found;
        }
        bool family_changed = !previous ||
            previous->stages.size() != artifact.stages.size();
        for (const auto& stage : artifact.stages)
        {
            const xray::render::r5::R5RenderGraphShaderStageArtifact* old_stage = nullptr;
            if (previous)
            {
                const auto found = std::ranges::find(previous->stages,
                    stage.stage,
                    &xray::render::r5::R5RenderGraphShaderStageArtifact::stage);
                if (found != previous->stages.end())
                    old_stage = &*found;
            }
            if (!old_stage || old_stage->source_identity != stage.source_identity ||
                old_stage->entry_point != stage.entry_point ||
                old_stage->spirv != stage.spirv)
            {
                family_changed = true;
                changed_sources.insert(stage.source_identity);
            }
        }
        if (family_changed)
            ++result.families;
    }
    result.sources = changed_sources.size();
    return result;
}
}

struct R5RenderDeviceRender::Impl
{
    explicit Impl(R5RenderDeviceRender& owner, xray::platform::PlatformRuntime& runtime)
        : platform(runtime), surface_provider(xray::platform::create_sdl_r5_vulkan_surface_provider(runtime)),
          graph_shader_compiler(
              xray::render::r5::read_r5_render_graph_vfs, nullptr,
              &shader_runtime.cache()),
          target(owner)
    {
        if (surface_provider)
            core = std::make_unique<VulkanCore>(
                *surface_provider, log_diagnostic, nullptr, &shader_runtime,
                strstr(Core.Params, "-r5-validation") != nullptr,
                &shader_runtime.cache_storage());
        benchmark = xray::render::r5::R5Benchmark::create(render_graph_builtins());
    }

    FrameWindowState window_state() const noexcept
    {
        const auto& observed = platform.window_state().observed;
        return { { observed.pixel_size.width, observed.pixel_size.height }, observed.minimized,
            !!psDeviceFlags.test(rsVSync) };
    }

    void publish_ui_extent(bool available = true) noexcept
    {
        const PixelExtent extent = available && core ? core->extent() : PixelExtent{};
        ui_state.set_extent({ extent.width, extent.height });
    }

    void update_dimensions(u32& width, u32& height, float& half_width, float& half_height) const noexcept
    {
        width = ui_state.extent.width;
        height = ui_state.extent.height;
        half_width = width * 0.5f;
        half_height = height * 0.5f;
    }

    void publish_device_dimensions() const noexcept
    {
        update_dimensions(Device.dwWidth, Device.dwHeight, Device.fWidth_2, Device.fHeight_2);
    }

    void complete_screenshot()
    {
        if (!core)
            return;

        xray::render::r5::ScreenshotImage screenshot;
        const xray::render::r5::ScreenshotReadbackResult result =
            core->take_screenshot_result(screenshot);
        if (result == xray::render::r5::ScreenshotReadbackResult::None)
            return;

        std::string filename = std::move(screenshot_filename);
        screenshot_filename.clear();
        if (result == xray::render::r5::ScreenshotReadbackResult::Failed)
        {
            Msg("! R5 screenshot retired: %s", filename.empty() ? "(unnamed)" : filename.c_str());
            return;
        }

        if (filename.empty() || screenshot.pixels.empty() ||
            screenshot.extent.width == 0 || screenshot.extent.height == 0)
        {
            Msg("! R5 screenshot encode skipped: captured image is incomplete");
            return;
        }

        xray::render::r5::remove_output_correction(screenshot);
        const std::size_t row_pitch = static_cast<std::size_t>(screenshot.extent.width) * 4;
        const xray::image::PixelFormat pixel_format =
            screenshot.format == xray::render::r5::ScreenshotPixelFormat::Bgra8 ?
            xray::image::PixelFormat::B8G8R8A8_UNorm :
            xray::image::PixelFormat::R8G8B8A8_UNorm;
        const xray::image::ImageView image = { screenshot.pixels.data(), screenshot.pixels.size(),
            screenshot.extent.width, screenshot.extent.height, row_pitch, pixel_format,
            xray::image::RowOrder::TopToBottom };
        const xray::image::EncodeResult encoded =
            xray::image::EncodeImage(image, xray::image::ImageFormat::Png);
        if (encoded.error != xray::image::EncodeError::None || encoded.bytes.empty() ||
            encoded.bytes.size() > std::numeric_limits<u32>::max())
        {
            Msg("! R5 screenshot encode failed: %s",
                encoded.detail.empty() ? "no PNG payload" : encoded.detail.c_str());
            return;
        }

        IWriter* writer = FS.w_open("$screenshots$", filename.c_str());
        if (!writer)
        {
            Msg("! R5 screenshot write failed: %s", filename.c_str());
            return;
        }
        writer->w(encoded.bytes.data(), static_cast<u32>(encoded.bytes.size()));
        FS.w_close(writer);
        Msg("* R5 screenshot wrote %s (%u bytes)", filename.c_str(),
            static_cast<unsigned>(encoded.bytes.size()));
    }

    void draw_notice()
    {
        const std::string_view notice = benchmark ? benchmark->notice() : capture.notice();
        if (notice.empty() || capture_frame)
            return;
        // That of the application exists only after the first level load, and other
        // code sets its color and alignment.
        if (!notice_font)
            _InitializeFont(notice_font, "ui_font_letterica18_russian", 0);
        CGameFont* const font = notice_font;
        const PixelExtent extent = core->extent();
        font->SetColor(color_rgba(255, 220, 120, 255));
        font->SetAligment(CGameFont::alLeft);
        font->OutSet(static_cast<float>(extent.width) * .02f, static_cast<float>(extent.height) * .04f);
        font->OutNext("%.*s", static_cast<int>(notice.size()), notice.data());
        // The engine has ended its part of the frame, but this one still accepts draws.
        g_bRendering = TRUE;
        font->OnRender();
        g_bRendering = FALSE;
    }

    // The times of the passes cost a little, so they are measured only for somebody who
    // reads them.
    bool wants_pass_times() const
    {
        return ps_r5_pass_times == 2 || (ps_r5_pass_times == 1 &&
            (psDeviceFlags.test(rsStatistic) || xray::profiler::active() || benchmark ||
                capture.waits_for_times()));
    }

    void finish_capture()
    {
        capture.update(*core);
        std::vector<xray::render::r5::CapturedImage> images;
        if (!core->take_capture(images))
            return;
        capture_frame = false;
        std::vector<xray::render::r5::R5CapturedShadowMap> shadow_maps;
        std::vector<xray::render::r5::R5CapturedDraws> draws;
        if (renderer)
            draws = renderer->take_captured_draws(&shadow_maps);
        capture.start(*core, std::move(images), std::move(draws), shadow_maps);
        // The player pressed a key for this, so it is no stutter.
        xray::profiler::frame_history().skip_frame();
    }

    void prepare_save_picture()
    {
        const xray::render::r5::R5FrameContents contents = {
            .game = std::exchange(game_rendered, false) && gameplay_graph_active,
            .main_menu = IsMainMenuActive(),
            .console = Console && Console->bVisible,
            .loading = Device.dwPrecacheFrame != 0,
        };
        const bool game = contents.only_the_game();
        const bool wanted = !save_picture_paths.empty() && !core->save_picture_reading();
        // The menu may open in any frame, so there is always a recent picture.
        constexpr u32 frames_between_pictures = 15;
        if (game && (wanted || ++frames_since_picture >= frames_between_pictures))
        {
            core->update_save_picture();
            frames_since_picture = 0;
        }
        if (wanted)
            core->read_save_picture();
    }

    void write_save_picture(bool wait) noexcept
    {
        xray::render::r5::ScreenshotImage picture;
        if (save_picture_paths.empty() || !core->take_save_picture(picture, wait))
            return;

        const std::string path = std::move(save_picture_paths.front());
        save_picture_paths.erase(save_picture_paths.begin());
        try
        {
            xray::render::r5::remove_output_correction(picture);
            const std::vector<std::byte> file = xray::render::r5::make_save_picture_file(picture);
            IWriter* writer = file.empty() ? nullptr : FS.w_open(path.c_str());
            if (writer)
            {
                writer->w(file.data(), static_cast<u32>(file.size()));
                FS.w_close(writer);
                return;
            }
        }
        catch (...)
        {
        }
        Msg("! R5 could not write the picture of the saved game: %s", path.c_str());
    }

    bool available() const noexcept { return core != nullptr; }

    void publish_factory() noexcept
    {
        R_ASSERT2(core, "R5 render factory requires a Vulkan core");
        if (!core)
            return;

        if (!factory)
            factory = std::make_unique<R5RenderFactory>(*core, ui_state, read_r5_loading_progress);
        R_ASSERT2(::RenderFactory == nullptr || ::RenderFactory == factory.get(),
            "Another renderer factory is already published");
        if (!::RenderFactory || ::RenderFactory == factory.get())
            ::RenderFactory = factory.get();
    }

    void publish_debug_renderer() noexcept
    {
        R_ASSERT2(::DRender == nullptr || ::DRender == &debug_renderer,
            "Another debug renderer is already published");
        if (!::DRender || ::DRender == &debug_renderer)
            ::DRender = &debug_renderer;
    }

    void publish_ui_renderer() noexcept
    {
        R_ASSERT2(core, "R5 UI renderer requires a Vulkan core");
        if (!core || ui_renderer)
            return;

        IUIRender* candidate = create_r5_ui_render(*core, ui_state);
        R_ASSERT2(candidate, "R5 UI renderer creation failed");
        R_ASSERT2(::UIRender == nullptr, "Another UI renderer is already published");
        if (!candidate)
            return;
        if (::UIRender)
        {
            destroy_r5_ui_render(candidate);
            return;
        }
        candidate->CreateUIGeom();
        ui_renderer = candidate;
        ::UIRender = ui_renderer;
    }

    void destroy_interface() noexcept
    {
        if (recording && core)
        {
            const Status status = core->end_frame();
            R_ASSERT2(!xray::render::r5::is_fatal(status), "R5 active frame termination failed during teardown");
        }
        recording = false;
        benchmark.reset();
        capture.finish(core.get());
        xr_delete(notice_font);
        if (!renderer)
            return;

        renderer->destroy();
        if (::Render == renderer.get())
            ::Render = nullptr;
        renderer.reset();
    }

    void destroy_ui_renderer() noexcept
    {
        if (::UIRender == ui_renderer)
            ::UIRender = nullptr;
        if (ui_renderer)
        {
            ui_renderer->DestroyUIGeom();
            destroy_r5_ui_render(ui_renderer);
            ui_renderer = nullptr;
        }
    }

    void shutdown() noexcept
    {
        if (core)
            write_save_picture(true);
        stop_preparing_shaders();
        destroy_interface();
        destroy_ui_renderer();
        ui_state.set_extent({});
        graph_runtime.reset();
        if (core)
            core->shutdown();
    }

    void run_shader_census()
    {
        if (shader_census_ran ||
            !strstr(Core.Params, "-r5-shader-census"))
        {
            return;
        }
        shader_census_ran = true;

        const auto results =
            xray::render::r5::run_r5_lighting_shader_census(shader_runtime);
        std::size_t compiled = 0;
        Msg("* R5 lighting shader census: %zu programs", results.size());
        for (const auto& result : results)
        {
            const auto stage =
                xray::render::r5::r5_shader_stage_name(result.program.stage);
            if (result.compiled)
            {
                ++compiled;
                Msg("* R5 census compiled: %s [%s] %s%s",
                    result.program.recipe_identity.c_str(), stage.data(),
                    result.program.source_identity.c_str(),
                    xray::render::r5::r5_shader_stage_suffix(
                        result.program.stage).data());
            }
            else
            {
                const std::string summary =
                    census_diagnostic_summary(result.diagnostics);
                Msg("! R5 census rejected: %s [%s] %s%s: %s",
                    result.program.recipe_identity.c_str(), stage.data(),
                    result.program.source_identity.c_str(),
                    xray::render::r5::r5_shader_stage_suffix(
                        result.program.stage).data(),
                    summary.c_str());
            }
        }
        Msg("* R5 lighting shader census complete: %zu compiled, %zu rejected",
            compiled, results.size() - compiled);
    }

    static std::vector<xray::render::r5::R5RenderGraphBuiltin> render_graph_builtins()
    {
        return {
            {"builtin.draw_stream.ui", "draw_stream<ui>"},
            {"builtin.draw_stream.captured_ui", "draw_stream<ui>"},
            {"builtin.draw_stream.wallmarks", "draw_stream<ordered>"},
            {"builtin.draw_stream.water", "draw_stream<ordered>"},
            {"builtin.draw_stream.transparent", "draw_stream<ordered>"},
            {"builtin.draw_stream.distortion", "draw_stream<ordered>"},
            {"builtin.draw_stream.flares", "draw_stream<ordered>"},
            {"builtin.draw.procedural", "draw<procedural>"},
            {"builtin.dispatch.compute", "dispatch<compute>"},
            {"builtin.frame.data", "storage_buffer<R5FrameData>"},
            {"builtin.frame.sunShadowData", "storage_buffer<R5SunShadowData>"},
            {"builtin.frame.drawCount", "uint"},
            {"builtin.frame.viewIndex", "uint"},
            {"builtin.frame.rainViewIndex", "uint"},
            {"builtin.frame.sunCascade0ViewIndex", "uint"},
            {"builtin.frame.sunCascade1ViewIndex", "uint"},
            {"builtin.frame.sunCascade2ViewIndex", "uint"},
            {"builtin.frame.gamma", "float"},
            {"builtin.frame.brightness", "float"},
            {"builtin.frame.contrast", "float"},
            {"builtin.frame.wetViewIndex", "uint"},
            {"builtin.environment.cloud0", "texture2d<environment>"},
            {"builtin.environment.cloud1", "texture2d<environment>"},
            {"builtin.environment.sky0", "texture_cube<environment>"},
            {"builtin.environment.sky1", "texture_cube<environment>"},
            {"builtin.environment.environment0", "texture_cube<environment>"},
            {"builtin.environment.environment1", "texture_cube<environment>"},
            {"builtin.environment.materialCurves", "texture3d<environment>"},
            {"builtin.environment.rain", "texture2d<environment>"},
            {"builtin.environment.rainSplash", "texture2d<environment>"},
            {"builtin.environment.waterNormal", "texture2d<environment>"},
            {"builtin.environment.waterDistortion", "texture2d<environment>"},
            {"builtin.environment.waterFoam", "texture2d<environment>"},
            {"builtin.environment.sunDisc", "texture2d<environment>"},
            {"builtin.environment.reflectionWeapon", "texture_cube<environment>"},
            {"builtin.environment.reflectionWindow", "texture_cube<environment>"},
            {"builtin.environment.reflectionCone", "texture_cube<environment>"},
            {"builtin.environment.smaaArea", "texture2d<environment>"},
            {"builtin.environment.smaaSearch", "texture2d<environment>"},
            {"builtin.environment.noise", "texture2d<environment>"},
            {"builtin.environment.waterFlow", "texture2d<environment>"},
            {"builtin.environment.waterSplashes", "texture2d_array<environment>"},
            {"builtin.environment.colorMap0", "texture2d<environment>"},
            {"builtin.environment.colorMap1", "texture2d<environment>"},
            {"builtin.environment.visorCracks", "texture2d<environment>"},
            {"builtin.scene.draws", "storage_buffer<R5DrawRecord>"},
            {"builtin.scene.geometries", "storage_buffer<R5GeometryRecord>"},
            {"builtin.scene.boxes", "storage_buffer<R5DrawBox>"},
            {"builtin.scene.instances", "storage_buffer<R5InstanceRecord>"},
            {"builtin.scene.grassBlades", "storage_buffer<R5GrassBlade>"},
            {"builtin.scene.grassBatches", "storage_buffer<R5GrassBatch>"},
            {"builtin.scene.grassRuns", "storage_buffer<R5GrassRun>"},
            {"builtin.scene.lights", "storage_buffer<R5LightRecord>"},
            {"builtin.scene.localShadows", "storage_buffer<R5LocalShadowRecord>"},
            {"builtin.scene.materialSamplers", "sampler_array<16>"},
            {"builtin.scene.materialTextures", "sampled_image_array"},
            {"builtin.scene.materials", "storage_buffer<R5MaterialRecord>"},
            {"builtin.scene.skinBatches", "storage_buffer<R5SkinBatch>"},
            {"builtin.scene.skinnedVertices", "storage_buffer<R5CanonicalVertex>"},
            {"builtin.scene.skins", "storage_buffer<R5SkinMatrix>"}
        };
    }

    static bool read_unless_stopped(void* stop, std::string_view path, std::vector<std::byte>& bytes)
    {
        return !*static_cast<const std::atomic<bool>*>(stop) &&
            xray::render::r5::read_r5_render_graph_vfs(nullptr, path, bytes);
    }

    // Compiles the shaders of the game while the menu is open or a level loads. They only go
    // to the shader cache: the switch to the graph of the game reads and checks them there as
    // always, compiles what is missing, and reports the errors.
    void prepare_gameplay_shaders()
    {
        stop_preparing_shaders();
        prepared_shaders = {};
        shaders_stop = false;
        const auto prepare = [this, half_floats = core->shader_float16(),
                                 vertex_waves = core->vertex_waves()]() noexcept
        {
            xray::profiler::name_thread("R5 shaders");
            try
            {
                xray::render::r5::R5RenderGraphShaderCompiler compiler(
                    read_unless_stopped, &shaders_stop, &shader_runtime.cache());
                compiler.use_half_floats(half_floats);
                compiler.use_vertex_waves(vertex_waves);
                xray::render::r5::R5RenderGraphRuntime graph(
                    read_unless_stopped, &shaders_stop, render_graph_builtins(), &compiler);
                std::string diagnostics;
                graph.stage_reload(GameplayRenderGraph, diagnostics);
                prepared_shaders = compiler.statistics();
            }
            catch (const std::exception&)
            {
            }
        };
        try
        {
            shader_thread = std::thread(prepare);
        }
        catch (const std::system_error&)
        {
            // The switch compiles all of them.
        }
    }

    void stop_preparing_shaders() noexcept
    {
        shaders_stop = true;
        if (shader_thread.joinable())
            shader_thread.join();
    }

    void load_bootstrap_render_graph()
    {
        graph_runtime =
            std::make_unique<xray::render::r5::R5RenderGraphRuntime>(
                xray::render::r5::read_r5_render_graph_vfs, nullptr,
                render_graph_builtins(),
                &graph_shader_compiler);
        std::string diagnostics;
        try
        {
            if (!graph_runtime->stage_reload(BootstrapRenderGraph,
                    diagnostics, stage_render_graph_layout, core.get()) ||
                !graph_runtime->publish_pending_at_frame_boundary(
                    diagnostics, publish_render_graph_layout, core.get()))
            {
                Msg("! R5 render graph bootstrap rejected: %s",
                    diagnostics.empty() ? "no diagnostic" :
                                          diagnostics.c_str());
                return;
            }
        }
        catch (const std::exception& error)
        {
            Msg("! R5 render graph bootstrap failed: %s", error.what());
            return;
        }
        catch (...)
        {
            Msg("! R5 render graph bootstrap failed with an unknown exception");
            return;
        }

        const auto* active = graph_runtime->active();
        Msg("* R5 render graph bootstrap published: generation %llu, %zu nodes, %zu shader programs",
            static_cast<unsigned long long>(active ? active->generation : 0),
            active ? active->compiled.nodes.size() : 0,
            active ? active->shader_artifacts.size() : 0);
        report_graph_shader_cache();
    }

    void report_graph_shader_cache() const
    {
        const auto& shaders = graph_shader_compiler.statistics();
        Msg("* R5 graph shader stages since start: %zu compiled, %zu from cache",
            shaders.compiled, shaders.cached);
    }

    void require_running(Status status) const
    {
        if (!xray::render::r5::is_fatal(status))
            return;
        stop(core->failure() == VK_ERROR_DEVICE_LOST ?
            "The graphics card stopped responding, or its driver restarted (Vulkan device lost). "
            "The game cannot continue and has to close. If this happens often, update the driver "
            "and undo any overclocking." :
            "The renderer cannot continue and the game has to close. The log names the reason.");
    }

    static void stop(const char* message)
    {
#if !defined(_WIN32) || defined(XRAY_PORTABLE_WINDOWS)
        // Debug.fatal() has a window only in a build with the Windows SDK.
        Msg("! %s", message);
        FlushLog();
        xray::platform::show_error_window(message);
#endif
        Debug.fatal(DEBUG_INFO, "%s", message);
    }

    // The graph takes over new settings when it is staged. Until that succeeds, the
    // old ones stay on the screen, so a failure is no reason to stop the game.
    void apply_graph_settings()
    {
        const bool new_scale = core->set_render_scale(static_cast<std::uint32_t>(ps_r5_render_scale));
        // A smaller scene would take smaller mip levels, which look blurred on the screen.
        const bool new_filter = core->set_texture_filter(static_cast<float>(ps_r__tf_Anisotropic),
            ps_r__tf_Mipbias, std::log2(static_cast<float>(ps_r5_render_scale) / 100.f),
            xray::render::r5::r5_map_filters(ps_r5_map_filters));
        const bool new_shadows =
            core->set_sun_shadow_sizes(r5_selected_sun_quality().resolutions);
        if (new_scale || new_filter || new_shadows)
        {
            forget_kept_graph();
            graph_settings_wait = true;
            graph_settings_retry_at = 0;
        }
        const u32 now = Device.TimerAsync_MMT();
        if (!graph_settings_wait || now < graph_settings_retry_at)
            return;
        graph_settings_retry_at = now + 1000;
        std::string diagnostics;
        graph_settings_wait = !stage_active_render_graph(diagnostics);
        if (graph_settings_wait)
            Msg("! R5 render graph rejected new settings: %s", diagnostics.c_str());
    }

    bool stage_active_render_graph(std::string& diagnostics)
    {
        const auto* active = graph_runtime ? graph_runtime->active() : nullptr;
        if (benchmark && benchmark->graph())
            active = benchmark->graph();
        return !active || !active->layout_plan || !active->resource_plan ||
            !active->synchronization_plan || !active->rendering_plan ||
            (core->stage_render_graph_layout(*active->layout_plan, *active->resource_plan,
                 *active->synchronization_plan, *active->rendering_plan, diagnostics) &&
                core->publish_render_graph_layout_at_frame_boundary(diagnostics));
    }

    bool restage_active_render_graph()
    {
        if (graph_runtime && !graph_runtime->active())
        {
            // The bootstrap graph cannot be created while the window has no extent.
            load_bootstrap_render_graph();
            return graph_runtime->active() != nullptr;
        }
        std::string diagnostics;
        if (!stage_active_render_graph(diagnostics))
        {
            if (!graph_restage_failed)
            {
                Msg("! R5 render graph resize restage rejected: %s",
                    diagnostics.empty() ? "no diagnostic" : diagnostics.c_str());
            }
            const u32 now = Device.TimerAsync_MMT();
            if (!graph_restage_failed)
                graph_restage_failed_at = now;
            graph_restage_failed = true;
            // Memory can come back, but do not show nothing forever.
            if (now - graph_restage_failed_at > 5000)
                stop("The renderer cannot allocate its images for this resolution. The log names the reason.");
            return false;
        }
        graph_restage_failed = false;
        graph_settings_wait = false;
        Msg("* R5 render graph resources restaged at %ux%u",
            core->extent().width, core->extent().height);
        return true;
    }

    void forget_kept_graph() noexcept
    {
        if (graph_runtime)
            graph_runtime->forget_kept();
        if (core)
            core->forget_kept_render_graph();
    }

    // The graph of the menu cannot show the world, only the background color. While a
    // level loads, the first frame that needs the graph of the game asks for it.
    void choose_graph_for_frame()
    {
        if (!g_pGameLevel || !g_pGamePersistent || Device.dwPrecacheFrame || !g_loading_events.empty())
            return;
        gameplay_graph_requested = !g_pGamePersistent->OnRenderPPUI_query();
        if (gameplay_graph_requested != gameplay_graph_active)
            switch_render_graph(gameplay_graph_requested ? GameplayRenderGraph : BootstrapRenderGraph);
    }

    // The menu and the game have a graph each. To make one of them takes longer than
    // many frames, so the other one is kept.
    bool switch_render_graph(std::string_view root_path)
    {
        if (!core || !graph_runtime || recording || core->extent().width == 0)
            return false;
        if (graph_runtime->switch_to_kept(root_path, switch_to_kept_render_graph, core.get()))
        {
            gameplay_graph_active = root_path == GameplayRenderGraph;
            return true;
        }
        // A level must not appear without the graph of the game, so wait for the rest.
        if (root_path == GameplayRenderGraph && shader_thread.joinable())
        {
            shader_thread.join();
            Msg("* R5 graph shader stages before the switch: %zu compiled, %zu from cache",
                prepared_shaders.compiled, prepared_shaders.cached);
        }
        std::string diagnostics;
        try
        {
            if (!graph_runtime->stage_reload(root_path, diagnostics,
                    stage_render_graph_layout, core.get()) ||
                !graph_runtime->publish_pending_and_keep_active(diagnostics,
                    publish_render_graph_layout_and_keep_active, core.get()))
            {
                Msg("! R5 automatic render graph switch rejected: %s",
                    diagnostics.empty() ? "no diagnostic" :
                                          diagnostics.c_str());
                return false;
            }
        }
        catch (const std::exception& error)
        {
            Msg("! R5 automatic render graph switch failed: %s", error.what());
            return false;
        }
        gameplay_graph_active = root_path == GameplayRenderGraph;
        const auto* active = graph_runtime->active();
        Msg("* R5 automatic render graph switch published: %s, generation %llu, %zu nodes",
            std::string(root_path).c_str(),
            static_cast<unsigned long long>(active ? active->generation : 0),
            active ? active->compiled.nodes.size() : 0);
        report_graph_shader_cache();
        return true;
    }

    bool reload_shaders()
    {
        const auto started = std::chrono::steady_clock::now();
        const auto* before = graph_runtime ? graph_runtime->active() : nullptr;
        const std::uint64_t retained_generation = before ? before->generation : 0;
        Msg("* R5 shader reload started: active generation %llu",
            static_cast<unsigned long long>(retained_generation));
        const auto reject = [&](const char* reason) {
            const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - started).count();
            Msg("! R5 shader reload rejected: retained generation %llu, %lld ms: %s",
                static_cast<unsigned long long>(retained_generation),
                static_cast<long long>(elapsed), reason);
            return false;
        };
        if (recording || !core || !graph_runtime)
            return reject("renderer is not between frames");
        std::string diagnostics;
        try
        {
            if (!graph_runtime->stage_shader_reload(diagnostics,
                    stage_render_graph_pipelines, core.get()))
                return reject(diagnostics.empty() ? "no diagnostic" : diagnostics.c_str());
            const ReloadChangeCounts changes = reload_change_counts(
                before, graph_runtime->pending());
            Msg("* R5 shader reload candidate: %zu changed sources, %zu affected families",
                changes.sources, changes.families);
            if (!graph_runtime->publish_pending_at_frame_boundary(diagnostics,
                    publish_render_graph_pipelines, core.get()))
                return reject(diagnostics.empty() ? "no diagnostic" : diagnostics.c_str());
        }
        catch (const std::exception& error)
        {
            return reject(error.what());
        }
        catch (...)
        {
            return reject("unknown exception");
        }
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - started).count();
        Msg("* R5 shader reload published: generation %llu, %lld ms",
            static_cast<unsigned long long>(
                graph_runtime->active()->generation),
            static_cast<long long>(elapsed));
        return true;
    }

    bool reload_render_graph()
    {
        const auto started = std::chrono::steady_clock::now();
        const auto* before = graph_runtime ? graph_runtime->active() : nullptr;
        const std::uint64_t retained_generation = before ? before->generation : 0;
        Msg("* R5 render graph reload started: active generation %llu",
            static_cast<unsigned long long>(retained_generation));
        const auto reject = [&](const char* reason) {
            const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - started).count();
            Msg("! R5 render graph reload rejected: retained generation %llu, %lld ms: %s",
                static_cast<unsigned long long>(retained_generation),
                static_cast<long long>(elapsed), reason);
            return false;
        };
        if (recording || !core || !graph_runtime)
            return reject("renderer is not between frames");
        std::string diagnostics;
        try
        {
            const std::string root_path = before && !before->root_path.empty() ?
                before->root_path : std::string(BootstrapRenderGraph);
            if (!graph_runtime->stage_reload(root_path,
                    diagnostics, stage_render_graph_layout, core.get()))
                return reject(diagnostics.empty() ? "no diagnostic" : diagnostics.c_str());
            const ReloadChangeCounts changes = reload_change_counts(
                before, graph_runtime->pending());
            Msg("* R5 render graph reload candidate: %zu changed sources, %zu affected families",
                changes.sources, changes.families);
            if (!graph_runtime->publish_pending_at_frame_boundary(
                    diagnostics, publish_render_graph_layout, core.get()))
                return reject(diagnostics.empty() ? "no diagnostic" : diagnostics.c_str());
        }
        catch (const std::exception& error)
        {
            return reject(error.what());
        }
        catch (...)
        {
            return reject("unknown exception");
        }
        const auto* active = graph_runtime->active();
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - started).count();
        Msg("* R5 render graph reload published: generation %llu, %zu nodes, %zu shader programs, %lld ms",
            static_cast<unsigned long long>(active->generation),
            active->compiled.nodes.size(), active->shader_artifacts.size(),
            static_cast<long long>(elapsed));
        return true;
    }

    void destroy_debug_renderer() noexcept
    {
        if (::DRender == &debug_renderer)
            ::DRender = nullptr;
    }

    void destroy_factory() noexcept
    {
        R_ASSERT2(!ui_renderer && !renderer, "R5 adapters must be destroyed before the render factory");
        if (::RenderFactory == factory.get())
            ::RenderFactory = nullptr;
        factory.reset();
    }

    xray::platform::PlatformRuntime& platform;
    std::unique_ptr<xray::render::r5::VulkanSurfaceProvider> surface_provider;
    xray::render::r5::R5ShaderRuntime shader_runtime;
    xray::render::r5::R5RenderGraphShaderCompiler
        graph_shader_compiler;
    std::unique_ptr<xray::render::r5::R5RenderGraphRuntime>
        graph_runtime;
    std::thread shader_thread;
    std::atomic<bool> shaders_stop = false;
    // Of the thread, when it has ended.
    xray::render::r5::R5RenderGraphShaderStatistics prepared_shaders;
    std::unique_ptr<VulkanCore> core;
    R5DebugRender debug_renderer;
    R5RenderTarget target;
    xray::render::r5::UiState ui_state;
    std::unique_ptr<R5RenderFactory> factory;
    IUIRender* ui_renderer = nullptr;
    std::unique_ptr<R5RenderInterface> renderer;
    std::string screenshot_filename;
    std::vector<std::string> save_picture_paths;
    xray::render::r5::R5CaptureWriter capture;
    // Only with -r5-bench.
    std::unique_ptr<xray::render::r5::R5Benchmark> benchmark;
    bool capture_frame = false;
    // Since the last WaitBeforeInput.
    bool frame_drawn = false;
    CGameFont* notice_font = nullptr;
    xray::render::r5::OutputCorrection correction;
    u32 frames_since_picture = 0;
    bool game_rendered = false;
    bool recording = false;
    bool shader_census_ran = false;
    bool gameplay_graph_requested = false;
    bool gameplay_graph_active = false;
    bool graph_restage_failed = false;
    u32 graph_restage_failed_at = 0;
    bool graph_settings_wait = false;
    u32 graph_settings_retry_at = 0;
};

R5RenderDeviceRender::R5RenderDeviceRender(xray::platform::PlatformRuntime& platform)
    : m_impl(std::make_unique<Impl>(*this, platform))
{
    m_impl->publish_factory();
    m_impl->publish_debug_renderer();
}

R5RenderDeviceRender::~R5RenderDeviceRender()
{
    m_impl->shutdown();
    m_impl->destroy_debug_renderer();
    m_impl->destroy_factory();
}

void R5RenderDeviceRender::Copy(IRenderDeviceRender&) {}
void R5RenderDeviceRender::setGamma(float value) { m_impl->correction.gamma = value; }
void R5RenderDeviceRender::setBrightness(float value) { m_impl->correction.brightness = value; }
void R5RenderDeviceRender::setContrast(float value) { m_impl->correction.contrast = value; }
void R5RenderDeviceRender::updateGamma()
{
    if (m_impl->core)
        m_impl->core->set_output_correction(m_impl->correction);
}
void R5RenderDeviceRender::OnDeviceDestroy(BOOL) { m_impl->destroy_interface(); }
void R5RenderDeviceRender::ValidateHW() {}
void R5RenderDeviceRender::DestroyHW() { m_impl->shutdown(); }
void R5RenderDeviceRender::Reset(HWND, u32& width, u32& height, float& half_width, float& half_height)
{
    R_ASSERT2(m_impl->available(), "R5 SDL Vulkan surface provider is unavailable");
    if (!m_impl->available())
        return;
    if (m_impl->renderer)
        m_impl->renderer->reset_begin();

    const Status status = m_impl->core->recreate_swapchain(m_impl->window_state());
    if (status == Status::Skipped)
        return;
    m_impl->publish_ui_extent(status == Status::Success || status == Status::SwapchainRecreated);
    m_impl->require_running(status);
    // Begin() tries again.
    if (!m_impl->restage_active_render_graph())
        return;

    m_impl->update_dimensions(width, height, half_width, half_height);
    if (m_impl->renderer)
        m_impl->renderer->reset_end();
}
void R5RenderDeviceRender::SetupStates() {}
void R5RenderDeviceRender::OnDeviceCreate(LPCSTR)
{
    R_ASSERT2(m_impl->available(), "R5 SDL Vulkan surface provider is unavailable");
    if (!m_impl->available())
        return;

    if (!m_impl->renderer)
        m_impl->renderer = std::make_unique<R5RenderInterface>(*this);

    R_ASSERT2(::Render == nullptr || ::Render == m_impl->renderer.get(),
        "Another renderer interface is already published");
    if (::Render && ::Render != m_impl->renderer.get())
        return;

    // IRenderable destruction dispatches through the global renderer even after a
    // producer clears its borrowed visual. Keep the candidate published throughout
    // transactional controlled-scene creation so every rollback has a live owner.
    ::Render = m_impl->renderer.get();
    m_impl->renderer->create();
    R_ASSERT2(m_impl->renderer->ready(), "R5 renderer interface creation failed");
    if (!m_impl->renderer->ready())
    {
        m_impl->renderer->destroy();
        if (::Render == m_impl->renderer.get())
            ::Render = nullptr;
        return;
    }

    Device.Statistic->OnDeviceCreate();
}
void R5RenderDeviceRender::Create(HWND, u32& width, u32& height, float& half_width, float& half_height, bool)
{
    R_ASSERT2(m_impl->available(), "R5 SDL Vulkan surface provider is unavailable");
    if (!m_impl->available())
        return;

    m_impl->run_shader_census();
    m_impl->graph_runtime.reset();
    const Status status = m_impl->core->initialize(m_impl->window_state());
    m_impl->publish_ui_extent(status == Status::Success || status == Status::SwapchainRecreated);
    R_ASSERT2(!xray::render::r5::is_fatal(status),
        "R5 XRAY_R5_V1 initialization failed; no R4 fallback is permitted");
    if (xray::render::r5::is_fatal(status))
        return;

    m_impl->graph_shader_compiler.use_half_floats(m_impl->core->shader_float16());
    m_impl->graph_shader_compiler.use_vertex_waves(m_impl->core->vertex_waves());
    m_impl->load_bootstrap_render_graph();
    m_impl->prepare_gameplay_shaders();
    m_impl->publish_ui_renderer();
    m_impl->update_dimensions(width, height, half_width, half_height);
}
void R5RenderDeviceRender::SetupGPU(BOOL, BOOL, BOOL) {}
void R5RenderDeviceRender::overdrawBegin() {}
void R5RenderDeviceRender::overdrawEnd() {}
void R5RenderDeviceRender::DeferredLoad(BOOL) {}
void R5RenderDeviceRender::ResourcesDeferredUpload() {}
void R5RenderDeviceRender::ResourcesDeferredUnload() {}
void R5RenderDeviceRender::ResourcesGetMemoryUsage(u32& a, u32& b, u32& c, u32& d) { a = b = c = d = 0; }
void R5RenderDeviceRender::ResourcesDestroyNecessaryTextures() {}
void R5RenderDeviceRender::ResourcesStoreNecessaryTextures() {}
void R5RenderDeviceRender::ResourcesDumpMemoryUsage() { Msg("* R5 resource memory accounting is unavailable"); }
void R5RenderDeviceRender::ResourcesPrefetchCreateTexture(LPCSTR) {}
bool R5RenderDeviceRender::HWSupportsShaderYUV2RGB() { return false; }
IRenderDeviceRender::DeviceState R5RenderDeviceRender::GetDeviceState()
{
    if (!m_impl->available())
        return dsLost;

    const FrameWindowState window = m_impl->window_state();
    if (window.minimized || window.pixel_extent.width == 0 || window.pixel_extent.height == 0)
        return dsLost;
    // Begin() tries to get the surface back. A reset would do more than that.
    if (m_impl->core->recovering_surface())
        return dsOK;

    const PixelExtent swapchain_extent = m_impl->core->extent();
    if (swapchain_extent.width != window.pixel_extent.width || swapchain_extent.height != window.pixel_extent.height ||
        m_impl->core->vsync() != window.vsync)
        return dsNeedReset;

    return dsOK;
}
BOOL R5RenderDeviceRender::GetForceGPU_REF() { return FALSE; }
u32 R5RenderDeviceRender::GetCacheStatPolys() { return 0; }
void R5RenderDeviceRender::Begin()
{
    R_ASSERT2(m_impl->available(), "R5 SDL Vulkan surface provider is unavailable");
    if (!m_impl->available())
        return;

    m_impl->recording = false;
    const bool drained = !m_impl->renderer || m_impl->renderer->drain_released_resources();
    R_ASSERT2(drained, "R5 deferred resource drain failed before frame begin");
    if (!drained)
        return;
    m_impl->apply_graph_settings();
    m_impl->choose_graph_for_frame();
    Status status = m_impl->core->begin_frame(m_impl->window_state());
    // Also covers a swapchain recreated by the previous end_frame(): the core does
    // not start a frame until the graph matches the swapchain again.
    if (status == Status::SwapchainRecreated &&
        m_impl->restage_active_render_graph())
    {
        status = m_impl->core->begin_frame(m_impl->window_state());
    }
    m_impl->publish_ui_extent(status == Status::Success || status == Status::SwapchainRecreated);
    m_impl->publish_device_dimensions();
    m_impl->require_running(status);
    m_impl->recording = status == Status::Success;
}
void R5RenderDeviceRender::Clear() {}
void R5RenderDeviceRender::End()
{
    R_ASSERT2(m_impl->available(), "R5 SDL Vulkan surface provider is unavailable");
    if (!m_impl->available())
        return;

    Status status = Status::Skipped;
    if (m_impl->recording)
    {
        m_impl->draw_notice();
        if (!m_impl->benchmark)
            m_impl->prepare_save_picture();
        status = m_impl->core->end_frame();
        m_impl->write_save_picture(false);
        m_impl->finish_capture();
        m_impl->core->measure_passes(m_impl->wants_pass_times());
        m_impl->frame_drawn = true;
    }
    m_impl->recording = false;
    if (m_impl->gameplay_graph_requested != m_impl->gameplay_graph_active)
    {
        m_impl->switch_render_graph(m_impl->gameplay_graph_requested ?
            GameplayRenderGraph : BootstrapRenderGraph);
    }
    if (m_impl->benchmark && m_impl->renderer)
    {
        m_impl->benchmark->frame_ended(*m_impl->core, *m_impl->renderer, m_impl->shader_runtime.cache(),
            status == Status::Success && m_impl->gameplay_graph_active);
    }
    m_impl->complete_screenshot();
    const bool drained = !m_impl->renderer || m_impl->renderer->drain_released_resources();
    m_impl->publish_ui_extent(status == Status::Success || status == Status::SwapchainRecreated);
    m_impl->publish_device_dimensions();
    R_ASSERT2(drained, "R5 deferred resource drain failed after frame end");
    m_impl->require_running(status);
}

void R5RenderDeviceRender::request_gameplay_graph(bool gameplay) noexcept
{
    m_impl->gameplay_graph_requested = gameplay;
    m_impl->game_rendered = gameplay;
}
void R5RenderDeviceRender::forget_kept_graph() noexcept { m_impl->forget_kept_graph(); }
void R5RenderDeviceRender::ClearTarget() {}
void R5RenderDeviceRender::SetCacheXform(Fmatrix& view, Fmatrix& projection)
{
    if (m_impl->renderer)
        m_impl->renderer->set_view_projection(view, projection);
}
void R5RenderDeviceRender::SetCacheXform_prev(Fmatrix& view, Fmatrix& projection)
{
    if (m_impl->renderer)
        m_impl->renderer->set_previous_view_projection(view, projection);
}
void R5RenderDeviceRender::OnAssetsChanged() {}
bool R5RenderDeviceRender::ReloadShaders() { return m_impl->reload_shaders(); }
bool R5RenderDeviceRender::ReloadRenderGraph() { return m_impl->reload_render_graph(); }
void R5RenderDeviceRender::FinishWriting() { m_impl->capture.finish(m_impl->core.get()); }
void R5RenderDeviceRender::WaitBeforeInput()
{
    if (!m_impl->available())
        return;
    m_impl->core->wait_before_input(ps_r5_late_input != 0);
    // For example, the window is hidden. A capture must not wait for the next frame then.
    if (!std::exchange(m_impl->frame_drawn, false))
        m_impl->capture.stop_waiting(*m_impl->core);
}
bool R5RenderDeviceRender::ReadyToShow()
{
    return m_impl->renderer && m_impl->renderer->ready_to_show();
}

bool R5RenderDeviceRender::CaptureFrame()
{
    if (!m_impl->core || m_impl->capture_frame || m_impl->capture.busy())
        return false;
    m_impl->capture_frame = true;
    m_impl->core->request_capture();
    if (m_impl->renderer)
        m_impl->renderer->capture_draws();
    return true;
}

xray::render::r5::MeshHandle R5RenderDeviceRender::create_static_mesh(
    const xray::render::r5::StaticMeshData& mesh) noexcept
{
    return m_impl->core ? m_impl->core->create_static_mesh(mesh) : xray::render::r5::MeshHandle{};
}

xray::render::r5::MeshHandle R5RenderDeviceRender::create_skinned_mesh(
    std::span<const xray::render::r5::R5GpuSkinnedVertex> vertices,
    std::span<const std::uint32_t> indices) noexcept
{
    return m_impl->core ? m_impl->core->create_skinned_mesh(vertices, indices) :
        xray::render::r5::MeshHandle{};
}

bool R5RenderDeviceRender::destroy_mesh(xray::render::r5::MeshHandle mesh) noexcept
{
    return m_impl->core && m_impl->core->destroy_mesh(mesh);
}

bool R5RenderDeviceRender::validate_geometry_slice(xray::render::r5::MeshHandle mesh,
    const xray::render::r5::GeometrySlice& slice) const noexcept
{
    return m_impl->core && m_impl->core->validate_geometry_slice(mesh, slice);
}

xray::render::r5::WorldPipelineHandle R5RenderDeviceRender::bootstrap_world_pipeline() const noexcept
{
    return m_impl->core ? m_impl->core->bootstrap_world_pipeline() :
        xray::render::r5::WorldPipelineHandle{};
}

xray::render::r5::WorldPipelineHandle R5RenderDeviceRender::bootstrap_sampled_opaque_pipeline() const noexcept
{
    return m_impl->core ? m_impl->core->bootstrap_sampled_opaque_pipeline() :
        xray::render::r5::WorldPipelineHandle{};
}

bool R5RenderDeviceRender::world_pipeline_compatibility(
    xray::render::r5::WorldPipelineHandle pipeline,
    xray::render::r5::WorldPipelineCompatibility& compatibility) const noexcept
{
    return m_impl->core && m_impl->core->world_pipeline_compatibility(pipeline, compatibility);
}

xray::render::r5::MainPassCompatibility R5RenderDeviceRender::main_pass_compatibility() const noexcept
{
    return m_impl->core ? m_impl->core->main_pass_compatibility() :
        xray::render::r5::MainPassCompatibility{};
}

xray::render::r5::TextureHandle R5RenderDeviceRender::create_sampled_image(
    const xray::render::r5::TextureImageDescription& image) noexcept
{
    return m_impl->core ? m_impl->core->create_sampled_image(image) : xray::render::r5::TextureHandle{};
}

xray::render::r5::TextureHandle R5RenderDeviceRender::reserve_sampled_image(
    const xray::render::r5::SampledImageInfo& anticipated) noexcept
{
    return m_impl->core ? m_impl->core->reserve_sampled_image(anticipated) :
        xray::render::r5::TextureHandle{};
}

bool R5RenderDeviceRender::enqueue_sampled_image(
    xray::render::r5::TextureHandle texture,
    xray::render::r5::R5PreparedSampledImage&& image) noexcept
{
    return m_impl->core && m_impl->core->enqueue_sampled_image(
        texture, std::move(image));
}

bool R5RenderDeviceRender::fail_sampled_image(
    xray::render::r5::TextureHandle texture) noexcept
{
    return m_impl->core && m_impl->core->fail_sampled_image(texture);
}

std::uint64_t R5RenderDeviceRender::texture_bytes() const
{
    return m_impl->core ? m_impl->core->texture_bytes() : 0;
}

bool R5RenderDeviceRender::texture_memory_short(std::uint64_t bytes) const
{
    return m_impl->core && m_impl->core->texture_memory_short(bytes);
}

std::vector<xray::render::r5::TextureHandle> R5RenderDeviceRender::reload_reduced_textures()
{
    return m_impl->core ? m_impl->core->reload_reduced_textures() :
        std::vector<xray::render::r5::TextureHandle>{};
}

bool R5RenderDeviceRender::destroy_sampled_image(xray::render::r5::TextureHandle texture) noexcept
{
    return m_impl->core && m_impl->core->destroy_sampled_image(texture);
}

bool R5RenderDeviceRender::sampled_image_info(xray::render::r5::TextureHandle texture,
    xray::render::r5::SampledImageInfo& info) const noexcept
{
    return m_impl->core && m_impl->core->sampled_image_info(texture, info);
}

bool R5RenderDeviceRender::sampled_images_loading() const noexcept
{
    return m_impl->core && m_impl->core->sampled_images_loading();
}

bool R5RenderDeviceRender::sampled_image_loading(
    xray::render::r5::TextureHandle texture) const noexcept
{
    return m_impl->core && m_impl->core->sampled_image_loading(texture);
}

bool R5RenderDeviceRender::sampled_image_ready(
    xray::render::r5::TextureHandle texture) const noexcept
{
    return m_impl->core && m_impl->core->sampled_image_ready(texture);
}

xray::render::r5::SampledOpaqueMaterialHandle R5RenderDeviceRender::create_sampled_opaque_material(
    xray::render::r5::TextureHandle texture, xray::render::r5::TextureHandle lightmap,
    xray::render::r5::R4MaterialRecipe recipe,
    const xray::render::r5::R4MaterialTextures& surface_textures,
    const xray::render::r5::R4SurfaceLighting& lighting) noexcept
{
    return m_impl->core ?
        m_impl->core->create_sampled_opaque_material(
            texture, lightmap, recipe, surface_textures, lighting) :
        xray::render::r5::SampledOpaqueMaterialHandle{};
}

bool R5RenderDeviceRender::destroy_sampled_opaque_material(
    xray::render::r5::SampledOpaqueMaterialHandle material) noexcept
{
    return m_impl->core && m_impl->core->destroy_sampled_opaque_material(material);
}

bool R5RenderDeviceRender::retain_sampled_opaque_material(
    xray::render::r5::SampledOpaqueMaterialHandle material) noexcept
{
    return m_impl->core && m_impl->core->retain_sampled_opaque_material(material);
}

bool R5RenderDeviceRender::release_sampled_opaque_material(
    xray::render::r5::SampledOpaqueMaterialHandle material) noexcept
{
    return m_impl->core && m_impl->core->release_sampled_opaque_material(material);
}

bool R5RenderDeviceRender::sampled_opaque_material_texture(
    xray::render::r5::SampledOpaqueMaterialHandle material,
    xray::render::r5::TextureHandle& texture) const noexcept
{
    return m_impl->core && m_impl->core->sampled_opaque_material_texture(material, texture);
}

bool R5RenderDeviceRender::validate_indexed_draw(const xray::render::r5::IndexedDraw& draw) const noexcept
{
    return m_impl->core && m_impl->core->validate_indexed_draw(draw);
}

bool R5RenderDeviceRender::publish_gameplay_scene(
    xray::render::r5::R5GameplaySceneSnapshot& snapshot,
    const xray::render::r5::R5GameplayEnvironmentImages& environment) noexcept
{
    return m_impl->recording && m_impl->core &&
        m_impl->core->publish_gameplay_scene(snapshot, environment);
}

void R5RenderDeviceRender::capture_ui() noexcept
{
    if (m_impl->core)
        m_impl->core->capture_ui();
}

void R5RenderDeviceRender::replay_captured_ui() noexcept
{
    if (m_impl->core)
        m_impl->core->replay_captured_ui();
}

bool R5RenderDeviceRender::abort_frame() noexcept
{
    if (!m_impl->recording || !m_impl->core)
        return false;
    // Recording stays active: End() still has to present the acquired image.
    return !xray::render::r5::is_fatal(m_impl->core->abort_frame());
}

bool R5RenderDeviceRender::recording_active() const noexcept
{
    return m_impl->recording;
}

std::uint64_t R5RenderDeviceRender::gameplay_frames_drawn() const noexcept
{
    return m_impl->core ? m_impl->core->gameplay_frames_drawn() : 0;
}

bool R5RenderDeviceRender::sun_wanted() const noexcept
{
    return !m_impl->core || m_impl->core->sun_wanted();
}

const xray::render::r5::FrameStatisticsSnapshot*
R5RenderDeviceRender::frame_statistics() const noexcept
{
    return m_impl->core ? &m_impl->core->frame_statistics() : nullptr;
}

const xray::profiler::GpuClockFiles* R5RenderDeviceRender::gpu_clock_files() const noexcept
{
    return m_impl->core ? m_impl->core->gpu_clock_files() : nullptr;
}

IRender_Target* R5RenderDeviceRender::render_target() noexcept
{
    return &m_impl->target;
}

u32 R5RenderDeviceRender::render_target_width() const noexcept
{
    return m_impl->core ? m_impl->core->extent().width : 0;
}

u32 R5RenderDeviceRender::render_target_height() const noexcept
{
    return m_impl->core ? m_impl->core->extent().height : 0;
}

std::array<u32, 2> R5RenderDeviceRender::scene_size() const noexcept
{
    const PixelExtent extent = m_impl->core ? m_impl->core->scene_extent() : PixelExtent{};
    return {std::max<u32>(extent.width, 1u), std::max<u32>(extent.height, 1u)};
}

void R5RenderDeviceRender::queue_save_picture(LPCSTR path)
{
    if (path && path[0])
        m_impl->save_picture_paths.emplace_back(path);
}

void R5RenderDeviceRender::forget_save_picture() noexcept
{
    if (m_impl->core)
        m_impl->core->forget_save_picture();
}

bool R5RenderDeviceRender::queue_screenshot(LPCSTR filename) noexcept
{
    if (!m_impl->core || !filename || !filename[0] || !m_impl->screenshot_filename.empty())
        return false;

    try
    {
        std::string pending_filename(filename);
        if (!m_impl->core->request_screenshot())
            return false;
        m_impl->screenshot_filename.swap(pending_filename);
        return true;
    }
    catch (...)
    {
        Msg("! R5 screenshot request rejected: filename allocation failed");
        return false;
    }
}
