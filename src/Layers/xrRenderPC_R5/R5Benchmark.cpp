#include "../../xrEngine/stdafx.h"
#include "R5Benchmark.h"

#include "R5FrameCapture.h"
#include "R5RenderGraphShaderCompiler.h"
#include "R5RenderGraphVfs.h"
#include "R5RenderInterface.h"
#include "R5VulkanCore.h"

#include "../../xrEngine/IGame_Level.h"
#include "../../xrEngine/XR_IOConsole.h"
#include "../../xrEngine/xr_input.h"
#include "../../xrEngine/xr_ioc_cmd.h"
#include "../../xrImageCodec/ImageCodec.h"
#include "../../xrProfiler/FrameHistory.h"
#include "../../xrProfiler/GpuClock.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <new>
#include <span>
#include <sstream>

extern const char* const xray_source_commit;
extern ENGINE_API BOOL bShowPauseString;

namespace xray::render::r5
{
namespace
{
// For the rain and the exposure, which start again in each turn. No time passes in the
// measured frames.
constexpr float WarmFrameSeconds = 1.f / 30.f;
// The GPU times of a frame arrive when the frames in flight have ended.
constexpr std::uint32_t LateFrames = VulkanCore::FramesInFlight;
constexpr std::uint32_t MinimumSettleFrames = 30;
constexpr double TextureSeconds = 15;
constexpr std::uint32_t MinimumRounds = 3;

// The folder of a variant is the context. What it does not have comes from the game.
bool read_variant_file(void* context, std::string_view path, std::vector<std::byte>& bytes)
{
    const std::string& folder = *static_cast<const std::string*>(context);
    if (!folder.empty() && r5_render_graph_vfs_path_is_safe(path))
    {
        std::string relative(path);
        std::ranges::replace(relative, '\\', '/');
        if (std::ifstream file(std::filesystem::path(folder) / relative, std::ios::binary); file)
        {
            const std::string text{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
            const auto data = std::as_bytes(std::span(text));
            bytes.assign(data.begin(), data.end());
            return true;
        }
    }
    return read_r5_render_graph_vfs(nullptr, path, bytes);
}

bool write_png(const std::filesystem::path& path, const std::vector<std::uint8_t>& pixels, PixelExtent extent)
{
    const xray::image::ImageView view = {pixels.data(), pixels.size(), extent.width, extent.height,
        std::size_t{extent.width} * 4, xray::image::PixelFormat::R8G8B8A8_UNorm};
    const xray::image::EncodeResult png = xray::image::EncodeImage(view, xray::image::ImageFormat::Png);
    std::ofstream file(path, std::ios::binary);
    file.write(reinterpret_cast<const char*>(png.bytes.data()), static_cast<std::streamsize>(png.bytes.size()));
    return png.error == xray::image::EncodeError::None && file.good();
}

std::string command_name(const std::string& command)
{
    return command.substr(0, command.find(' '));
}

double seconds_since(std::chrono::steady_clock::time_point begin)
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
}
} // namespace

std::unique_ptr<R5Benchmark> R5Benchmark::create(std::vector<R5RenderGraphBuiltin> builtins)
{
    constexpr std::string_view option = "-r5-bench ";
    const std::string_view parameters = Core.Params;
    const std::size_t begin = parameters.find(option);
    if (begin == std::string_view::npos)
        return nullptr;
    const std::string_view rest = parameters.substr(begin + option.size());
    const std::string path(rest.substr(0, rest.find(' ')));
    std::ifstream file(path, std::ios::binary);
    std::ostringstream text;
    text << file.rdbuf();
    R5BenchmarkPlan plan;
    std::string error;
    if (!file || !parse_r5_benchmark_plan(text.str(), plan, error))
    {
        Msg("! R5 benchmark: cannot use %s: %s", path.c_str(), file ? error.c_str() : "it cannot be read");
        return nullptr;
    }
    return std::unique_ptr<R5Benchmark>(new R5Benchmark(std::move(plan), std::move(builtins)));
}

R5Benchmark::R5Benchmark(R5BenchmarkPlan plan, std::vector<R5RenderGraphBuiltin> builtins)
    : plan_(std::move(plan)), builtins_(std::move(builtins)), variants_(plan_.variants.size())
{
}

R5Benchmark::~R5Benchmark()
{
    if (state_ == State::Settling || state_ == State::Measuring)
    {
        g_bBenchmark = false;
        Device.seqFrame.Remove(this);
        if (pInput)
            IR_Release();
    }
}

const R5LoadedRenderGraph* R5Benchmark::graph() const noexcept
{
    return state_ == State::Measuring && variants_[active_variant_].graph ?
        variants_[active_variant_].graph->pending() : nullptr;
}

std::string_view R5Benchmark::notice() const noexcept
{
    return picture_requested_ ? std::string_view() : std::string_view(notice_);
}

void R5Benchmark::OnFrame()
{
    // The game has done its part of the frame, so only the renderer sees this.
    if (state_ == State::Measuring && frame_ < plan_.warm_frames)
        Device.fTimeDelta = WarmFrameSeconds;
}

void R5Benchmark::IR_OnKeyboardPress(int key)
{
    if (key == DIK_ESCAPE)
        stop_ = true;
}

void R5Benchmark::frame_ended(
    VulkanCore& core, R5RenderInterface& renderer, R5ShaderCache& cache, bool in_game)
{
    if (state_ == State::Ended)
        return;
    if (stop_ || (state_ == State::Waiting && pInput && pInput->iGetAsyncKeyState(DIK_ESCAPE)))
    {
        end(core, "stopped");
        return;
    }
    if (!in_game || Device.dwPrecacheFrame || !g_pGameLevel || !g_pGameLevel->bReady)
        return;
    try
    {
        ++frame_;
        if (state_ == State::Waiting)
            start(core, cache);
        else if (state_ == State::Settling)
            settle(core, renderer);
        else
            measure(core, renderer);
    }
    catch (const std::exception& error)
    {
        Msg("! R5 benchmark: %s", error.what());
        end(core, "failed");
    }
    frame_end_ = Clock::now();
}

void R5Benchmark::start(VulkanCore& core, R5ShaderCache& cache)
{
    for (std::size_t index = 0; index != variants_.size(); ++index)
        load_graph(index, core, cache);
    IR_Capture();
    Device.seqFrame.Add(this, REG_PRIORITY_LOW);
    begin_view(core);
}

void R5Benchmark::load_graph(std::size_t index, VulkanCore& core, R5ShaderCache& cache)
{
    const R5BenchmarkVariant& plan = plan_.variants[index];
    for (const std::string& setting : plan.settings)
    {
        const std::string name = command_name(setting);
        if (!Console->GetCommand(name.c_str()))
            return fail_variant(index, "there is no console command " + name);
    }
    // A setting can change the plan of the graph.
    apply_settings(index);
    void* const folder = const_cast<std::string*>(&plan.folder);
    R5RenderGraphShaderCompiler compiler(read_variant_file, folder, &cache);
    compiler.use_half_floats(core.shader_float16());
    // The compiler is not needed after this.
    variants_[index].graph =
        std::make_unique<R5RenderGraphRuntime>(read_variant_file, folder, builtins_, &compiler);
    std::string diagnostics;
    if (!variants_[index].graph->stage_reload("r5/rendergraphs/gameplay.json", diagnostics))
        fail_variant(index, std::move(diagnostics));
    restore_settings();
}

void R5Benchmark::fail_variant(std::size_t variant, std::string error)
{
    Msg("! R5 benchmark: %s is left out: %s", plan_.variants[variant].name.c_str(), error.c_str());
    variants_[variant].error = std::move(error);
    variants_[variant].graph.reset();
}

void R5Benchmark::freeze(bool frozen)
{
    // While it is set, nothing else can pause or continue the game, and a paused game
    // does not wait for the monitor.
    g_bBenchmark = false;
    Device.Pause(frozen, TRUE, TRUE, "r5_benchmark");
    bShowPauseString = FALSE;
    g_bBenchmark = frozen;
}

void R5Benchmark::begin_view(VulkanCore& core)
{
    if (!variants_.front().error.empty())
        return end(core, "failed");
    if (views_.size() == plan_.views.size())
        return end(core, "complete");
    restore_settings();
    freeze(false);
    state_ = State::Settling;
    views_.emplace_back();
    notice_ = "Benchmark: preparing " + view().name + ". Escape ends it.";
    view_begin_ = Clock::now();
    frame_ = 0;
    command_ = 0;
}

void R5Benchmark::settle(VulkanCore& core, R5RenderInterface& renderer)
{
    const double seconds = seconds_since(view_begin_);
    const std::vector<R5BenchmarkCommand>& commands = view().commands;
    for (; command_ != commands.size() && commands[command_].seconds <= seconds; ++command_)
        Console->Execute(commands[command_].text.c_str());
    if (command_ != commands.size() || seconds < plan_.settle_seconds || frame_ < MinimumSettleFrames ||
        (core.sampled_images_loading() && seconds < plan_.settle_seconds + TextureSeconds))
    {
        return;
    }
    freeze(true);
    state_ = State::Measuring;
    view_begin_ = Clock::now();
    round_ = 0;
    step_ = 0;
    next_turn(core, renderer);
}

void R5Benchmark::next_turn(VulkanCore& core, R5RenderInterface& renderer)
{
    for (;;)
    {
        if (step_ == variants_.size())
        {
            step_ = 0;
            ++round_;
            if (round_ >= MinimumRounds &&
                seconds_since(view_begin_) >= plan_.seconds / static_cast<double>(plan_.views.size()))
            {
                write(core, "running");
                return begin_view(core);
            }
        }
        // Every other round runs backwards, so a clock that falls slowly costs all the same.
        const std::size_t variant = round_ % 2 == 0 ? step_ : variants_.size() - 1 - step_;
        ++step_;
        if (begin_turn(core, renderer, variant))
            return;
        if (variant == 0)
            return end(core, "failed");
    }
}

bool R5Benchmark::begin_turn(VulkanCore& core, R5RenderInterface& renderer, std::size_t variant)
{
    if (!variants_[variant].error.empty())
        return false;
    active_variant_ = variant;
    apply_settings(variant);
    const R5LoadedRenderGraph& graph = *variants_[variant].graph->pending();
    std::string diagnostics;
    if (!core.stage_render_graph_layout(*graph.layout_plan, *graph.resource_plan,
            *graph.synchronization_plan, *graph.rendering_plan, diagnostics) ||
        !core.publish_render_graph_layout_at_frame_boundary(diagnostics))
    {
        fail_variant(variant, std::move(diagnostics));
        return false;
    }
    // Nothing that another variant has drawn may count for this one.
    core.clear_persistent_resources();
    renderer.forget_previous_frames();
    views_.back().turns.push_back({.variant = variant, .round = round_});
    const std::string& name = plan_.variants[variant].name;
    notice_ = "Benchmark: " + view().name + " (" + std::to_string(views_.size()) + " of " +
        std::to_string(plan_.views.size()) + "), round " + std::to_string(round_ + 1) + ", " + name +
        ". Escape ends it.";
    if (round_ == 0)
    {
        // Names the culprit if a shader stops the GPU.
        Msg("* R5 benchmark: %s, %s", view().name.c_str(), name.c_str());
        FlushLog();
    }
    frame_ = 0;
    return true;
}

void R5Benchmark::measure(VulkanCore& core, R5RenderInterface& renderer)
{
    if (picture_requested_)
    {
        take_picture(core);
        return next_turn(core, renderer);
    }
    if (frame_ > plan_.warm_frames + LateFrames)
        add_sample(core, seconds_since(frame_end_) * 1000.);
    if (frame_ < plan_.warm_frames + LateFrames + plan_.measured_frames)
        return;
    picture_requested_ = round_ == 0 && core.request_screenshot();
    if (!picture_requested_)
        next_turn(core, renderer);
}

void R5Benchmark::add_sample(const VulkanCore& core, double frame_ms)
{
    Turn& turn = views_.back().turns.back();
    turn.frame_ms.push_back(static_cast<float>(frame_ms));
    const profiler::GpuClock clock = profiler::frame_history().gpu_clock();
    turn.gpu_mhz.push_back(clock.known ? clock.mhz : 0.f);
    turn.gpu_limits |= clock.limits;
    if (core.frame_statistics().gpu.available)
        turn.gpu_ms.push_back(static_cast<float>(core.frame_statistics().gpu.milliseconds));
    for (const FrameStatisticsNode& node : core.frame_statistics().nodes)
    {
        if (node.gpu.available)
            turn.node_ms[node.name].push_back(static_cast<float>(node.gpu.milliseconds));
    }
}

void R5Benchmark::take_picture(VulkanCore& core)
{
    picture_requested_ = false;
    ScreenshotImage image;
    if (core.take_screenshot_result(image) != ScreenshotReadbackResult::Captured)
        return;
    if (image.format == ScreenshotPixelFormat::Bgra8)
    {
        for (std::size_t pixel = 0; pixel + 4 <= image.pixels.size(); pixel += 4)
            std::swap(image.pixels[pixel], image.pixels[pixel + 2]);
    }
    for (std::size_t pixel = 0; pixel + 4 <= image.pixels.size(); pixel += 4)
        image.pixels[pixel + 3] = 255;
    const std::filesystem::path folder = plan_.output;
    const std::string name = view().name + "_" + plan_.variants[active_variant_].name;
    if (active_variant_ == 0)
    {
        write_png(folder / (name + ".png"), image.pixels, image.extent);
        baseline_picture_ = std::move(image.pixels);
        return;
    }
    Picture& picture = views_.back().pictures.emplace_back();
    picture.variant = active_variant_;
    picture.difference = compare_r5_pictures(baseline_picture_, image.pixels);
    if (picture.difference.changed > 0)
    {
        write_png(folder / (name + ".png"), image.pixels, image.extent);
        write_png(folder / (name + "_difference.png"), picture.difference.picture, image.extent);
    }
    picture.difference.picture = {};
}

void R5Benchmark::apply_settings(std::size_t variant)
{
    restore_settings();
    for (const std::string& setting : plan_.variants[variant].settings)
    {
        const std::string name = command_name(setting);
        IConsole_Command::TStatus value = {};
        Console->GetCommand(name.c_str())->Status(value);
        changed_settings_.emplace_back(name, value);
        Console->Execute(setting.c_str());
    }
}

void R5Benchmark::restore_settings()
{
    for (; !changed_settings_.empty(); changed_settings_.pop_back())
        Console->Execute((changed_settings_.back().first + " " + changed_settings_.back().second).c_str());
}

void R5Benchmark::write(const VulkanCore& core, std::string_view end) const
{
    const CapturePrivacy privacy;
    CaptureJson json(privacy);
    const profiler::GpuClockFiles* const clock = core.gpu_clock_files();
    json.begin_object();
    json.integer("format", 1);
    json.text("end", end);
    json.text("commit", xray_source_commit);
    json.text("gpu", core.device_properties().deviceName);
    json.text("driver", core.driver_description());
    json.integer("width", core.extent().width);
    json.integer("height", core.extent().height);
    json.integer("gpu_clock_maximum_mhz", clock ? clock->maximum_mhz() : 0);
    json.compact(true);
    json.begin_array("variants");
    for (std::size_t index = 0; index != variants_.size(); ++index)
    {
        json.begin_object();
        json.text("name", plan_.variants[index].name);
        json.text("error", variants_[index].error);
        json.end_object();
    }
    json.end_array();
    json.begin_array("views");
    for (std::size_t index = 0; index != views_.size(); ++index)
    {
        json.begin_object();
        json.text("name", plan_.views[index].name);
        json.begin_array("pictures");
        for (const Picture& picture : views_[index].pictures)
        {
            json.begin_object();
            json.text("variant", plan_.variants[picture.variant].name);
            json.integer("largest", picture.difference.largest);
            json.number("mean", picture.difference.mean);
            json.number("changed", picture.difference.changed);
            json.end_object();
        }
        json.end_array();
        json.begin_array("turns");
        for (const Turn& turn : views_[index].turns)
        {
            json.begin_object();
            json.text("variant", plan_.variants[turn.variant].name);
            json.integer("round", turn.round);
            json.numbers("frame_ms", turn.frame_ms);
            json.numbers("gpu_ms", turn.gpu_ms);
            json.numbers("gpu_mhz", turn.gpu_mhz);
            json.begin_array("gpu_limits");
            if (clock)
            {
                for (const std::string& limit : clock->limit_names({.limits = turn.gpu_limits, .known = true}))
                    json.text({}, limit);
            }
            json.end_array();
            json.begin_object("node_ms");
            for (const auto& [node, times] : turn.node_ms)
                json.numbers(node, times);
            json.end_object();
            json.end_object();
        }
        json.end_array();
        json.end_object();
    }
    json.end_array();
    json.end_object();
    const std::filesystem::path path = std::filesystem::path(plan_.output) / "raw.json";
    std::ofstream file(path, std::ios::binary);
    file << json.result() << '\n';
    file.close();
    if (!file)
        Msg("! R5 benchmark: cannot write %s", path.string().c_str());
}

void R5Benchmark::end(const VulkanCore& core, std::string_view reason)
{
    if (state_ == State::Settling || state_ == State::Measuring)
    {
        restore_settings();
        g_bBenchmark = false;
        Device.seqFrame.Remove(this);
        IR_Release();
    }
    state_ = State::Ended;
    notice_ = "Benchmark: ending the game.";
    write(core, reason);
    Msg("* R5 benchmark: %.*s", static_cast<int>(reason.size()), reason.data());
    Console->Execute("quit");
}
} // namespace xray::render::r5
