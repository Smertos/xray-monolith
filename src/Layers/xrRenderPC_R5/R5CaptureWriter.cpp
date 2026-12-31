#include "../../xrEngine/stdafx.h"
#include "R5CaptureWriter.h"

#include "R5VulkanCore.h"

#include "../../xrEngine/Environment.h"
#include "../../xrEngine/IGame_Level.h"
#include "../../xrEngine/IGame_Persistent.h"
#include "../../xrEngine/XR_IOConsole.h"
#include "../../xrImageCodec/ImageCodec.h"
#include "../../xrProfiler/FrameHistory.h"
#include "../../xrProfiler/GpuClock.h"

#include <algorithm>
#include <array>
#include <bitset>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>

extern const char* const xray_source_commit;

namespace xray::render::r5
{
namespace
{
constexpr std::size_t LogLines = 400;
constexpr std::size_t SlowestFrames = 20;
constexpr std::size_t SlowestLoadingFrames = 5;
constexpr std::size_t RecentFrames = 1000;
} // namespace

struct CaptureJob
{
    std::filesystem::path folder;
    CapturePrivacy privacy;
    CaptureJson json{privacy};
    std::vector<CapturedImage> images;
    CaptureCamera camera;
    OutputCorrection correction;
    std::string log;
};

namespace
{
CapturePrivacy personal_data()
{
    CapturePrivacy privacy;
    string_path game_folder;
    FS.update_path(game_folder, "$fs_root$", "");
    std::string game = static_cast<const char*>(native_path(game_folder));
    while (game.ends_with('/'))
        game.pop_back();
    for (std::string folder : {game, std::string(std::getenv("HOME") ? std::getenv("HOME") : "")})
    {
        const bool is_game = folder == game;
        privacy.hide(folder, is_game ? "<game>" : "<home>");
        std::ranges::replace(folder, '/', '\\');
        privacy.hide(std::move(folder), is_game ? "<game>" : "<home>");
    }
    privacy.hide(Core.UserName, "<user>");
    privacy.hide(Core.CompName, "<computer>");
    return privacy;
}

void write_vector(CaptureJson& json, std::string_view key, const Fvector& value)
{
    json.numbers(key, std::array{value.x, value.y, value.z});
}

void write_game(CaptureJson& json)
{
    json.begin_object("game");
    json.text("level", capture_text(g_pGameLevel ? g_pGameLevel->name().c_str() : nullptr));
    json.integer("frame", Device.dwFrame);
    json.boolean("paused", Device.Paused());
    json.begin_object("camera");
    write_vector(json, "position", Device.vCameraPosition);
    write_vector(json, "direction", Device.vCameraDirection);
    write_vector(json, "up", Device.vCameraTop);
    json.number("vertical_field_of_view", Device.fFOV);
    json.end_object();
    if (g_pGameLevel && g_pGamePersistent)
    {
        CEnvironment& environment = g_pGamePersistent->Environment();
        const shared_str weather = environment.GetWeather();
        const u32 seconds = static_cast<u32>(std::max(environment.GetGameTime(), 0.f));
        string32 time;
        xr_sprintf(time, "%02u:%02u:%02u", seconds / 3600 % 24, seconds / 60 % 60, seconds % 60);
        json.text("weather", capture_text(weather.c_str()));
        json.text("time_of_day", time);
        if (const CEnvDescriptorMixer* current = environment.CurrentEnv)
        {
            json.number("rain", current->rain_density);
            json.number("fog", current->fog_density);
            json.number("far_plane", current->far_plane);
        }
    }
    json.end_object();
}

void write_settings(CaptureJson& json)
{
    if (!Console)
        return;
    json.compact(true);
    json.begin_array("settings_changed");
    for (const auto& setting : Console->ChangedSettings())
    {
        json.begin_object();
        json.text("name", setting.name.c_str());
        json.text("value", setting.value.c_str());
        json.text("default", setting.initial.c_str());
        json.end_object();
    }
    json.end_array();
    json.compact(false);
}

// When every pass takes longer at the same time, this tells whether the GPU ran slower.
void write_gpu_clock(CaptureJson& json, const std::vector<profiler::FrameTimes>& frames,
    const profiler::GpuClockFiles& files)
{
    std::vector<float> clocks;
    std::map<std::string, std::int64_t> limited_frames;
    for (const profiler::FrameTimes& frame : frames)
    {
        clocks.push_back(frame.gpu_clock.known ? static_cast<float>(frame.gpu_clock.mhz) : std::nanf(""));
        for (const std::string& limit : files.limit_names(frame.gpu_clock))
            ++limited_frames[limit];
    }
    json.integer("gpu_clock_maximum_mhz", files.maximum_mhz());
    json.numbers("gpu_clock_mhz_oldest_first", clocks);
    json.compact(true);
    json.begin_object("gpu_limits_in_frames");
    for (const auto& [limit, count] : limited_frames)
        json.integer(limit, count);
    json.end_object();
    json.compact(false);
}

// The last frames of the game together. A single frame says little about what is slow.
void write_recent_frames(CaptureJson& json, const std::vector<profiler::FrameTimes>& all)
{
    std::vector<const profiler::FrameTimes*> frames;
    for (auto frame = all.rbegin(); frame != all.rend() && frames.size() != RecentFrames; ++frame)
    {
        if (!frame->loading)
            frames.push_back(&*frame);
    }
    json.begin_object("recent_frames");
    json.integer("frames", static_cast<std::int64_t>(frames.size()));
    if (frames.empty())
        return json.end_object();
    const auto write = [&](std::string_view key, const auto& value_of) {
        std::vector<float> values;
        double sum = 0;
        for (const profiler::FrameTimes* frame : frames)
        {
            values.push_back(static_cast<float>(value_of(*frame)));
            sum += values.back();
        }
        const auto at = [&](std::size_t percent) {
            const auto place = values.begin() + static_cast<std::ptrdiff_t>((values.size() - 1) * percent / 100);
            std::ranges::nth_element(values, place);
            return *place;
        };
        json.begin_object(key);
        json.number("mean", sum / static_cast<double>(values.size()));
        json.number("median", at(50));
        json.number("percentile_95", at(95));
        json.end_object();
    };
    const auto sum_of = [&](auto member) {
        std::int64_t sum = 0;
        for (const profiler::FrameTimes* frame : frames)
            sum += frame->*member;
        return sum;
    };
    json.compact(true);
    write("total_ms", [](const auto& frame) { return frame.total_ms; });
    for (std::size_t phase = 0; phase != profiler::PhaseCount; ++phase)
    {
        write(profiler::phase_name(static_cast<profiler::Phase>(phase)),
            [phase](const auto& frame) { return frame.phase_ms[phase]; });
    }
    write("unexplained", profiler::unexplained_ms);
    write("scheduler_updates", [](const auto& frame) { return frame.scheduler_updates; });
    if (frames.front()->processor_ms >= 0)
    {
        write("processor_ms", [](const auto& frame) { return frame.processor_ms; });
        json.integer("disk_faults", sum_of(&profiler::FrameTimes::disk_faults));
        json.integer("waits", sum_of(&profiler::FrameTimes::waits));
        json.integer("preemptions", sum_of(&profiler::FrameTimes::preemptions));
        const auto& cores = profiler::frame_history().cores();
        json.begin_array("cores");
        for (std::size_t core = 0; core != cores.size(); ++core)
        {
            std::int64_t used = 0;
            std::int64_t measured = 0;
            double clocks = 0;
            for (const profiler::FrameTimes* frame : frames)
            {
                if (frame->core != core)
                    continue;
                ++used;
                measured += frame->core_mhz != 0;
                clocks += frame->core_mhz;
            }
            if (used == 0)
                continue;
            json.begin_object();
            json.integer("core", static_cast<std::int64_t>(core));
            json.boolean("fast", cores[core].fast);
            json.integer("frames", used);
            if (measured != 0)
                json.integer("mean_mhz", std::lround(clocks / static_cast<double>(measured)));
            if (cores[core].maximum_mhz != 0)
                json.integer("maximum_mhz", cores[core].maximum_mhz);
            json.end_object();
        }
        json.end_array();
    }
    json.compact(false);
    json.end_object();
}

void write_history(CaptureJson& json, const profiler::GpuClockFiles* gpu_clock_files)
{
    const std::vector<profiler::FrameTimes> frames = profiler::frame_history().frames();
    std::vector<float> totals;
    std::vector<double> ages(frames.size());
    double age = 0;
    for (std::size_t index = frames.size(); index-- != 0;)
    {
        ages[index] = age;
        age += frames[index].total_ms;
    }
    std::vector<float> input_delays;
    for (const profiler::FrameTimes& frame : frames)
    {
        totals.push_back(frame.total_ms);
        input_delays.push_back(frame.input_delay_ms >= 0 ? frame.input_delay_ms : std::nanf(""));
    }

    const auto write_slowest = [&](std::string_view key, bool loading, std::size_t limit)
    {
        std::vector<const profiler::FrameTimes*> slowest;
        for (const profiler::FrameTimes& frame : frames)
        {
            if (frame.loading == loading)
                slowest.push_back(&frame);
        }
        const std::size_t count = std::min(slowest.size(), limit);
        std::ranges::partial_sort(slowest, slowest.begin() + static_cast<std::ptrdiff_t>(count),
            std::ranges::greater{}, &profiler::FrameTimes::total_ms);
        json.begin_array(key);
        for (std::size_t index = 0; index != count; ++index)
        {
            const profiler::FrameTimes& frame = *slowest[index];
            json.begin_object();
            json.number("seconds_ago", ages[static_cast<std::size_t>(&frame - frames.data())] / 1000.);
            json.number("total_ms", frame.total_ms);
            if (frame.gpu_ms >= 0)
                json.number("gpu_ms", frame.gpu_ms);
            else
                json.null("gpu_ms");
            if (frame.input_delay_ms >= 0)
                json.number("input_delay_ms", frame.input_delay_ms);
            if (gpu_clock_files && frame.gpu_clock.known)
            {
                json.integer("gpu_clock_mhz", frame.gpu_clock.mhz);
                json.integer("gpu_requested_mhz", frame.gpu_clock.requested_mhz);
                json.begin_array("gpu_limits");
                for (const std::string& limit : gpu_clock_files->limit_names(frame.gpu_clock))
                    json.text({}, limit);
                json.end_array();
            }
            if (frame.processor_ms >= 0)
            {
                json.number("processor_ms", frame.processor_ms);
                json.integer("disk_faults", frame.disk_faults);
                json.integer("waits", frame.waits);
                json.integer("preemptions", frame.preemptions);
                json.integer("core", frame.core);
                if (frame.core_mhz != 0)
                    json.integer("core_mhz", frame.core_mhz);
            }
            json.integer("scheduler_updates", frame.scheduler_updates);
            json.number("unexplained", profiler::unexplained_ms(frame));
            for (std::size_t phase = 0; phase != profiler::PhaseCount; ++phase)
            {
                if (frame.phase_ms[phase] > 0)
                    json.number(profiler::phase_name(static_cast<profiler::Phase>(phase)), frame.phase_ms[phase]);
            }
            if (frame.slowest_script_ms > 0)
            {
                json.text("slowest_script", frame.slowest_script.data());
                json.number("slowest_script_ms", frame.slowest_script_ms);
            }
            if (const profiler::SlowItems* items = profiler::frame_history().slow_items(frame.number))
            {
                constexpr std::array<std::string_view, profiler::ItemCount> keys = {
                    "slowest_object", "slowest_spawn", "slowest_file", "slowest_sound"};
                for (std::size_t item = 0; item != items->size(); ++item)
                {
                    if ((*items)[item].ms == 0)
                        continue;
                    json.text(keys[item], capture_text((*items)[item].name.data()));
                    json.number(std::string(keys[item]) + "_ms", (*items)[item].ms);
                }
            }
            json.end_object();
        }
        json.end_array();
    };
    json.begin_object("history");
    json.integer("frames", static_cast<std::int64_t>(frames.size()));
    json.numbers("frame_ms_oldest_first", totals);
    json.numbers("input_delay_ms_oldest_first", input_delays);
    if (gpu_clock_files)
        write_gpu_clock(json, frames, *gpu_clock_files);
    write_recent_frames(json, frames);
    json.compact(true);
    write_slowest("slowest_frames", false, SlowestFrames);
    write_slowest("slowest_loading_frames", true, SlowestLoadingFrames);
    json.compact(false);
    json.end_object();
}

void write_render_times(CaptureJson& json, const VulkanCore& core)
{
    const FrameStatisticsSnapshot& statistics = core.frame_statistics();
    json.begin_object("cpu_ms");
    for (std::size_t stage = 0; stage != statistics.cpu.size(); ++stage)
    {
        if (statistics.cpu[stage].available)
        {
            json.number(frame_profile_stage_name(static_cast<FrameProfileStage>(stage)),
                statistics.cpu[stage].milliseconds);
        }
    }
    json.end_object();
    json.compact(true);
    json.begin_array("graph_nodes");
    for (const FrameStatisticsNode& node : statistics.nodes)
    {
        if (!node.active)
            continue;
        json.begin_object();
        json.text("name", node.name);
        json.number("cpu_ms", node.cpu.milliseconds);
        if (node.gpu.available)
            json.number("gpu_ms", node.gpu.milliseconds);
        else
            json.null("gpu_ms");
        json.end_object();
    }
    json.end_array();
    json.compact(false);
}

// Takes the states of the shadow maps out of the images. The GPU did not draw the maps
// whose bit is set, because they can darken nothing that the camera sees.
std::bitset<R5ShadowViewStates> take_waiting_shadow_maps(std::vector<CapturedImage>& images)
{
    std::bitset<R5ShadowViewStates> waiting;
    const auto found = std::ranges::find(images, R5CapturedShadowViews, &CapturedImage::source);
    if (found == images.end())
        return waiting;
    std::array<std::array<std::uint32_t, 2>, R5ShadowViewStates> states = {};
    std::memcpy(states.data(), found->bytes.data(), std::min(sizeof(states), found->bytes.size()));
    for (std::size_t index = 0; index != states.size(); ++index)
        waiting[index] = states[index][0] != 0 && states[index][1] == 0;
    images.erase(found);
    return waiting;
}

// The share of each shadow map of the sun that the frame reads, or 0 for one that it did
// not draw.
std::array<float, 3> take_sun_shadow_shares(std::vector<CapturedImage>& images)
{
    std::array<float, 3> shares = {};
    const auto found = std::ranges::find(images, R5CapturedSunViews, &CapturedImage::source);
    if (found == images.end())
        return shares;
    R5GpuSunViews views = {};
    std::memcpy(&views, found->bytes.data(), std::min(sizeof(views), found->bytes.size()));
    images.erase(found);
    for (std::size_t index = 0; index != views.size(); ++index)
    {
        const auto& limits = views[index].limits;
        const auto size = [&](std::size_t axis) {
            return std::max(-static_cast<float>(limits[axis]) - static_cast<float>(limits[axis + 2]), 0.f) /
                R5SunViewScale / 2.f;
        };
        shares[index] = views[0].sees_sky ? size(0) * size(1) : 0.f;
    }
    return shares;
}

void write_shadow_maps(CaptureJson& json, const std::vector<R5CapturedShadowMap>& maps,
    const std::bitset<R5ShadowViewStates>& waiting)
{
    json.compact(true);
    json.begin_array("shadow_maps");
    for (const R5CapturedShadowMap& map : maps)
    {
        json.begin_object();
        json.numbers("light", map.light);
        json.number("range", map.range);
        json.text("view", map.view);
        json.integer("size", map.size);
        if (map.drawn.empty())
            json.null("drawn");
        else
        {
            json.text(waiting.test(map.state) ? "waits" : "drawn", map.drawn);
            if (!map.moving.empty())
                json.text("moving", map.moving);
            if (map.moved >= 0.f)
                json.number("moved_mm", map.moved * 1000.f);
            if (!map.with_level)
                json.text("level", "kept");
            json.integer("draws", map.draws);
            json.integer("triangles", static_cast<std::int64_t>(map.triangles));
        }
        json.end_object();
    }
    json.end_array();
    json.compact(false);
}

void write_draws(CaptureJson& json, std::vector<R5CapturedDraws>& draws)
{
    std::ranges::sort(draws, std::ranges::greater{}, &R5CapturedDraws::triangles);
    std::uint64_t count = 0;
    std::uint64_t triangles = 0;
    for (const R5CapturedDraws& group : draws)
    {
        count += group.count;
        triangles += group.triangles;
    }
    json.begin_object("counters");
    json.integer("draws", static_cast<std::int64_t>(count));
    json.integer("triangles", static_cast<std::int64_t>(triangles));
    json.end_object();
    json.compact(true);
    json.begin_array("draws");
    for (const R5CapturedDraws& group : draws)
    {
        json.begin_object();
        json.integer("triangles", static_cast<std::int64_t>(group.triangles));
        json.integer("count", group.count);
        json.text("object", group.object);
        json.text("model", group.model);
        json.text("shader", group.shader);
        json.text("texture", group.texture);
        if (!group.lightmap.empty())
            json.text("lightmap", group.lightmap);
        json.text("seen_by", group.hud ? "camera, near" : group.camera ? "camera" : "shadow maps only");
        json.end_object();
    }
    json.end_array();
    json.compact(false);
}

void write_memory(CaptureJson& json, const VulkanCore& core, std::span<const CapturedImage> images)
{
    std::size_t free_bytes = 0;
    std::size_t reserved = 0;
    std::size_t resident = 0;
    vminfo(&free_bytes, &reserved, &resident);
    const auto megabytes = [](std::uint64_t bytes) { return static_cast<double>(bytes) / (1 << 20); };
    const R5VulkanHeapBudget video = core.video_memory();
    json.begin_object("memory_mb");
    json.number("process", megabytes(resident));
    std::size_t used = 0;
    std::size_t unused = 0;
    if (heap_usage(used, unused))
    {
        json.number("heap_used", megabytes(used));
        json.number("heap_unused", megabytes(unused));
    }
    std::uint64_t image_bytes = 0;
    for (const CapturedImage& image : images)
        image_bytes += image.bytes.size();
    json.number("capture", megabytes(image_bytes));
    json.number("system_available", megabytes(r5_available_system_memory()));
    json.number("video", megabytes(video.usage));
    json.number("video_budget", megabytes(video.budget));
    json.number("textures", megabytes(core.texture_bytes()));
    json.end_object();
}

std::string last_log_lines(const CapturePrivacy& privacy)
{
    std::string text;
    const u32 count = LogLineCount();
    for (u32 index = count > LogLines ? count - static_cast<u32>(LogLines) : 0; index < count; ++index)
    {
        xr_string line;
        if (LogLine(index, line))
            (text += privacy.clean(line.c_str())) += '\n';
    }
    return text;
}

bool write_file(const std::filesystem::path& path, const void* data, std::size_t size)
{
    std::ofstream file(path, std::ios::binary);
    file.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
    file.close();
    return file.good();
}

bool write_png(const std::filesystem::path& path, const std::vector<std::uint8_t>& pixels, VkExtent2D extent)
{
    const xray::image::ImageView view = {pixels.data(), pixels.size(), extent.width, extent.height,
        std::size_t{extent.width} * 4, xray::image::PixelFormat::R8G8B8A8_UNorm};
    const xray::image::EncodeResult png = xray::image::EncodeImage(view, xray::image::ImageFormat::Png);
    return png.error == xray::image::EncodeError::None && write_file(path, png.bytes.data(), png.bytes.size());
}

// Removes the correction of the monitor from the final picture, as for screenshots.
void remove_correction(CapturePicture& picture, VkExtent2D extent, const OutputCorrection& correction)
{
    ScreenshotImage image;
    image.extent = {extent.width, extent.height};
    image.pixels = std::move(picture.pixels);
    image.correction = correction;
    remove_output_correction(image);
    picture.pixels = std::move(image.pixels);
}

bool write_images(CaptureJob& job)
{
    bool complete = true;
    CaptureJson& json = job.json;
    json.compact(true);
    json.begin_array("images");
    for (std::size_t index = 0; index != job.images.size(); ++index)
    {
        CapturedImage image = std::exchange(job.images[index], {});
        CapturePicture picture = convert_capture_image(image, job.camera);
        image.bytes = {};
        const bool final = image.source == "final";
        if (picture.pixels.empty())
            continue;
        if (final)
        {
            remove_correction(picture, image.extent, job.correction);
            picture.alpha.clear();
        }
        std::string name = image.source;
        std::ranges::replace(name, '.', '_');
        if (!write_png(job.folder / (name + ".png"), picture.pixels, image.extent))
        {
            complete = false;
            continue;
        }
        json.begin_object();
        json.text("file", name + ".png");
        if (!picture.alpha.empty())
        {
            std::vector<std::uint8_t> gray(picture.alpha.size() * 4, 255);
            for (std::size_t pixel = 0; pixel != picture.alpha.size(); ++pixel)
                std::fill_n(&gray[pixel * 4], 3, picture.alpha[pixel]);
            if (write_png(job.folder / (name + "_alpha.png"), gray, image.extent))
                json.text("alpha_file", name + "_alpha.png");
            else
                complete = false;
        }
        json.integer("width", image.extent.width);
        json.integer("height", image.extent.height);
        json.text("copied_after", image.node);
        json.text("meaning", picture.meaning);
        json.number("white", picture.white);
        json.numbers("minimum", picture.minimum);
        json.numbers("maximum", picture.maximum);
        json.end_object();
    }
    json.end_array();
    json.compact(false);
    return complete;
}

bool run(CaptureJob& job)
{
    std::error_code error;
    std::filesystem::create_directories(job.folder, error);
    if (error)
        return false;
    const bool images = write_images(job);
    job.json.end_object();
    const std::string text = job.json.result() + "\n";
    return write_file(job.folder / "capture.json", text.data(), text.size()) &&
        write_file(job.folder / "log.txt", job.log.data(), job.log.size()) && images;
}
} // namespace

R5CaptureWriter::~R5CaptureWriter()
{
    if (thread_.joinable())
        thread_.join();
}

void R5CaptureWriter::start(const VulkanCore& core, std::vector<CapturedImage> images,
    std::vector<R5CapturedDraws> draws, const std::vector<R5CapturedShadowMap>& shadow_maps)
{
    if (busy())
        return;
    try
    {
        auto job = std::make_shared<CaptureJob>();
        job->privacy = personal_data();
        const std::time_t now = std::time(nullptr);
        std::array<char, 32> time = {};
        std::strftime(time.data(), time.size(), "%Y-%m-%d_%H-%M-%S", std::localtime(&now));
        name_ = "captures/" + capture_folder_name(time.data(),
            g_pGameLevel ? job->privacy.clean(capture_text(g_pGameLevel->name().c_str())) : "menu");
        string_path folder;
        FS.update_path(folder, "$app_data_root$", name_.c_str());
        job->folder = static_cast<const char*>(native_path(folder));
        const auto waiting_maps = take_waiting_shadow_maps(images);
        const auto sun_shares = take_sun_shadow_shares(images);
        job->images = std::move(images);
        job->correction = core.output_correction();
        job->camera.near_plane = near_plane_of(Device.mProject.m);
        if (g_pGameLevel && g_pGamePersistent && g_pGamePersistent->Environment().CurrentEnv)
            job->camera.far_plane = g_pGamePersistent->Environment().CurrentEnv->far_plane;
        job->log = last_log_lines(job->privacy);

        CaptureJson& json = job->json;
        const VkPhysicalDeviceProperties& device = core.device_properties();
        json.begin_object();
        json.integer("format", 1);
        json.text("time", time.data());
        json.text("commit", xray_source_commit);
        json.text("command_line", Core.Params);
        json.text("gpu", device.deviceName);
        json.text("driver", core.driver_description());
        json.integer("width", core.extent().width);
        json.integer("height", core.extent().height);
        write_game(json);
        write_memory(json, core, job->images);
        write_history(json, core.gpu_clock_files());
        write_settings(json);
        write_shadow_maps(json, shadow_maps, waiting_maps);
        json.numbers("sun_shadow_maps_read", sun_shares);
        write_draws(json, draws);

        // Without the passes, wait until the GPU has finished the next frame. The one of
        // the picture also copied the images.
        const bool measured = std::ranges::any_of(
            core.frame_statistics().nodes, &FrameStatisticsNode::active);
        job_ = std::move(job);
        frames_to_wait_ = measured ? 0 : VulkanCore::FramesInFlight + 1;
        if (measured)
            stop_waiting(core);
    }
    catch (...)
    {
        job_.reset();
        Msg("! R5 capture: not enough memory");
        show_notice("The capture failed. See the log.");
    }
}

void R5CaptureWriter::stop_waiting(const VulkanCore& core)
{
    const std::shared_ptr<CaptureJob> job = std::move(job_);
    if (!job)
        return;
    try
    {
        write_render_times(job->json, core);
        state_ = State::Writing;
        thread_ = std::thread([this, job]
        {
            bool written = false;
            try
            {
                written = run(*job);
            }
            catch (...)
            {
            }
            state_ = written ? State::Written : State::Failed;
        });
        show_notice("Writing " + name_);
    }
    catch (...)
    {
        state_ = State::Idle;
        Msg("! R5 capture: not enough memory");
        show_notice("The capture failed. See the log.");
    }
}

void R5CaptureWriter::update(const VulkanCore& core)
{
    if (job_ && --frames_to_wait_ == 0)
        stop_waiting(core);
    report();
}

void R5CaptureWriter::report()
{
    const State state = state_;
    if (state == State::Idle || state == State::Writing)
        return;
    if (thread_.joinable())
        thread_.join();
    state_ = State::Idle;
    if (state == State::Written)
    {
        Msg("* R5 capture: wrote %s", name_.c_str());
        show_notice("Saved " + name_);
    }
    else
    {
        Msg("! R5 capture: %s is not complete. Is the disk full?", name_.c_str());
        show_notice("The capture is not complete: " + name_);
    }
}

void R5CaptureWriter::finish(const VulkanCore* core)
{
    if (core)
        stop_waiting(*core);
    if (thread_.joinable())
        thread_.join();
    report();
}

void R5CaptureWriter::show_notice(std::string text)
{
    notice_ = std::move(text);
    notice_end_ = std::chrono::steady_clock::now() + std::chrono::seconds(6);
}

std::string_view R5CaptureWriter::notice() const noexcept
{
    return std::chrono::steady_clock::now() < notice_end_ ? std::string_view(notice_) : std::string_view();
}
} // namespace xray::render::r5
