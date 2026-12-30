#include "R5FrameCapture.h"
#include "../../src/xrProfiler/FrameHistory.h"
#include "../../src/xrProfiler/GpuClock.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <string>
#include <thread>
#include <vector>

namespace r5_frame_capture_tests
{
using namespace xray::render::r5;
namespace profiler = xray::profiler;

void Require(bool condition, const std::string& message)
{
    if (condition)
        return;
    std::cerr << "FAIL: " << message << '\n';
    std::exit(EXIT_FAILURE);
}

template <class T>
CapturedImage Image(std::string source, VkFormat format, std::uint32_t width, std::uint32_t height,
    const std::vector<T>& values)
{
    CapturedImage image{.source = std::move(source), .node = "node", .format = format, .extent = {width, height}};
    image.bytes.resize(values.size() * sizeof(T));
    std::memcpy(image.bytes.data(), values.data(), image.bytes.size());
    return image;
}

void DepthBecomesDistance(float near_plane)
{
    constexpr float far_plane = 500.f;
    const float depth_scale = far_plane / (far_plane - near_plane);
    const float projection[4][4] = {
        {1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, depth_scale, 1}, {0, 0, -depth_scale * near_plane, 0}};
    const CaptureCamera camera = {.near_plane = near_plane_of(projection), .far_plane = far_plane};
    const auto depth = [&](float distance) {
        return projection[2][2] + projection[3][2] / distance;
    };
    const CapturePicture picture = convert_capture_image(Image<float>("gameplay_near_solid_depth.depth",
        VK_FORMAT_D32_SFLOAT, 4, 1, {depth(20.f), depth(100.f), 1.f, depth(near_plane)}), camera);
    Require(picture.white == 200.f && picture.alpha.empty(), "the depth picture has a wrong range");
    Require(std::abs(picture.pixels[0] - 25.5f) <= 1.f && std::abs(picture.pixels[4] - 127.5f) <= 1.f &&
            picture.pixels[8] == 255 && picture.pixels[12] == 0,
        "the depth picture does not show the distance");
    const CapturePicture shadow = convert_capture_image(
        Image<float>("gameplay_sun_shadow_opaque0.depth", VK_FORMAT_D32_SFLOAT, 2, 1, {.5f, 1.f}), camera);
    Require(shadow.pixels[0] == 128 && shadow.pixels[4] == 255, "a shadow map shows other values than its own");
}

void BrightPixelsDoNotHideTheOthers()
{
    // 1.0, 4.0 and 1024.0 in half precision, and NaN.
    constexpr std::uint16_t one = 0x3c00, four = 0x4400, sun = 0x6400, not_a_number = 0x7e00;
    std::vector<std::uint16_t> values;
    for (int pixel = 0; pixel != 1000; ++pixel)
        values.insert(values.end(), {one, four, 0, one});
    std::fill_n(values.begin(), 4, sun);
    std::fill_n(values.begin() + 4, 4, not_a_number);
    const CapturePicture picture = convert_capture_image(
        Image("gameplay_lighting.sceneColor", VK_FORMAT_R16G16B16A16_SFLOAT, 100, 10, values), {});
    // The smallest value above zero, and the largest one.
    const CapturePicture extremes = convert_capture_image(Image<std::uint16_t>("a",
        VK_FORMAT_R16G16B16A16_SFLOAT, 1, 1, {0x0001, 0x7bff, 0x8000, 0xbc00}), {});
    Require(extremes.maximum[0] == 0x1p-24f && extremes.maximum[1] == 65504.f &&
            extremes.minimum[2] == 0.f && extremes.minimum[3] == -1.f, "half precision is read wrongly");
    Require(picture.white == 4.f && picture.maximum[0] == 1024.f, "the brightest pixel sets the range");
    Require(picture.pixels[8] == 64 && picture.pixels[9] == 255 && picture.pixels[10] == 0,
        "colors are not relative to white");
    Require(picture.pixels[4] == 0 && picture.pixels[0] == 255, "NaN or the sun has a wrong color");
}

void AlphaIsAPictureOfItsOwn()
{
    const CapturePicture picture = convert_capture_image(Image<std::uint8_t>("gameplay_rigid.albedo",
        VK_FORMAT_B8G8R8A8_UNORM, 2, 1, {10, 20, 30, 40, 50, 60, 70, 80}), {});
    Require(picture.pixels == std::vector<std::uint8_t>({30, 20, 10, 255, 70, 60, 50, 255}),
        "the channels are in the wrong order");
    Require(picture.alpha == std::vector<std::uint8_t>({40, 80}), "the fourth channel is lost");
    const CapturePicture opaque = convert_capture_image(Image<std::uint8_t>("a", VK_FORMAT_R8G8B8A8_UNORM,
        2, 1, {1, 2, 3, 255, 4, 5, 6, 255}), {});
    Require(opaque.alpha.empty(), "a constant channel needs no picture");
}

void DamagedImagesGiveNoPicture()
{
    Require(convert_capture_image({}, {}).pixels.empty(), "an empty image gave a picture");
    Require(convert_capture_image(Image<std::uint8_t>("a", VK_FORMAT_R8G8B8A8_UNORM, 2, 2, {1, 2, 3}), {})
            .pixels.empty(), "a short image gave a picture");
    Require(convert_capture_image(Image<std::uint8_t>("a", VK_FORMAT_R8_UNORM, 1, 1, {1}), {})
            .pixels.empty(), "an unknown format gave a picture");
    R5CaptureReadback readback;
    R5VulkanMemoryAllocator allocator;
    Require(!readback.record(VK_NULL_HANDLE, allocator, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_GENERAL,
                {.format = VK_FORMAT_R8_UNORM, .extent = {1, 1}}) &&
            !readback.record(VK_NULL_HANDLE, allocator, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_GENERAL,
                {.format = VK_FORMAT_R8G8B8A8_UNORM}) && readback.empty(),
        "an image that cannot be read was recorded");
}

void NamesOfThePlayerAreHidden()
{
    CapturePrivacy privacy;
    privacy.hide("anna", "<user>");
    privacy.hide("/home/anna", "<home>");
    privacy.hide("/home/anna/Games/Anomaly", "<game>");
    privacy.hide("", "<nothing>");
    privacy.hide("x", "<letter>");
    Require(privacy.clean("open /home/anna/Games/Anomaly/db/a.db0") == "open <game>/db/a.db0",
        "the folder of the game is visible");
    Require(privacy.clean("/home/anna/.config") == "<home>/.config", "the home folder is visible");
    Require(privacy.clean("Anna - quicksave_1, xray_ANNA.log") == "<user> - quicksave_1, xray_<user>.log",
        "the name of the player is visible");
    Require(privacy.clean("hosanna annabelle x") == "hosanna annabelle x", "other words were changed");
}

void JsonIsValid()
{
    CapturePrivacy privacy;
    privacy.hide("anna", "<user>");
    CaptureJson json(privacy);
    json.begin_object();
    json.text("text", "a \"quote\", \\ and \xe9\n of anna");
    json.number("half", .5);
    json.number("not a number", std::nan(""));
    json.integer("count", -3);
    json.boolean("yes", true);
    json.begin_array("empty");
    json.end_array();
    json.compact(true);
    json.begin_array("rows");
    for (int row = 0; row != 2; ++row)
    {
        json.begin_object();
        json.integer("row", row);
        json.numbers("values", std::array{1.f, 2.5f});
        json.begin_array("names");
        json.text({}, "a");
        json.text({}, "b");
        json.end_array();
        json.end_object();
    }
    json.end_array();
    json.compact(false);
    json.null("none");
    json.end_object();
    const std::string expected = R"({
  "text": "a \"quote\", \\ and \u00e9\u000a of <user>",
  "half": 0.5,
  "not a number": null,
  "count": -3,
  "yes": true,
  "empty": [],
  "rows": [
    {"row": 0, "values": [1, 2.5], "names": ["a", "b"]},
    {"row": 1, "values": [1, 2.5], "names": ["a", "b"]}
  ],
  "none": null
})";
    Require(json.result() == expected, "wrong JSON:\n" + json.result());
}

void HistoryKeepsTheLastFrames()
{
    using namespace std::chrono_literals;
    profiler::FrameHistory history;
    profiler::FrameHistory::Clock::time_point now{};
    history.begin_frame(now);
    const std::uint32_t first = history.current_number();
    constexpr std::size_t count = profiler::FrameHistory::Capacity + 100;
    int named = 0;
    for (std::size_t frame = 0; frame != count; ++frame)
    {
        history.add(profiler::Phase::Physics, 2.);
        history.add(profiler::Phase::Physics, 3.);
        if (frame == count - 7)
            history.set_loading();
        if (frame == count - 5)
        {
            const auto object = [&](const char* name) { return [name, &named] { ++named; return name; }; };
            history.add_script(.5, object("quick"));
            history.add_script(4., object("slow"));
            history.add_script(77., object("a name of an object that is longer than all names in the game"));
            history.add_script(6., object("later"));
        }
        now += frame == count - 5 ? 80ms : 10ms;
        history.begin_frame(now);
        // The GPU ends two frames later.
        if (frame >= 2)
            history.set_gpu_time(first + static_cast<std::uint32_t>(frame) - 2, 7., 12.);
    }
    const std::vector<profiler::FrameTimes> frames = history.frames();
    Require(frames.size() == profiler::FrameHistory::Capacity, "the history has a wrong length");
    const auto slowest = std::ranges::max_element(frames, {}, &profiler::FrameTimes::total_ms);
    Require(slowest == frames.end() - 5 && std::abs(slowest->total_ms - 80.f) < .01f,
        "the stutter is missing or at the wrong place");
    Require(slowest->phase_ms[static_cast<std::size_t>(profiler::Phase::Physics)] == 5.f &&
            slowest->gpu_ms == 7.f && frames.back().gpu_ms < 0.f &&
            slowest->input_delay_ms == 12.f && frames.back().input_delay_ms < 0.f,
        "a frame has the times of another one");
    Require(slowest->slowest_script_ms == 77.f && named == 2 &&
            std::string(slowest->slowest_script.data()) == "a name of an object that is longer than all nam" &&
            slowest->phase_ms[static_cast<std::size_t>(profiler::Phase::Lua)] == 87.5f &&
            (slowest + 1)->slowest_script_ms == 0.f, "the slowest script is wrong");
    Require(std::ranges::count(frames, true, &profiler::FrameTimes::loading) == 1 &&
            (frames.end() - 7)->loading, "the wrong frames were behind the loading screen");
    history.skip_frame();
    history.begin_frame(now + 5s);
    Require(history.frames().size() == frames.size() &&
            history.frames().back().number == frames.back().number, "a skipped frame counts");
    for (std::size_t phase = 0; phase != profiler::PhaseCount; ++phase)
    {
        Require(std::string(profiler::phase_name(static_cast<profiler::Phase>(phase))) != "unknown",
            "a phase has no name");
    }
}

// The files of two cards of the i915 driver, in a folder that stands for /sys.
void GpuClockComesFromTheRightCard()
{
    // A colon cannot be in a name on Windows, and the driver exists only on Linux.
#if defined(__linux__)
    namespace fs = std::filesystem;
    const fs::path sys = fs::temp_directory_path() / ("xray-gpu-clock-" + std::to_string(std::random_device{}()));
    const auto write = [&](const char* card, const char* file, const char* value) {
        const fs::path folder = sys / "dev/char" / card / "gt/gt0";
        fs::create_directories(folder);
        std::ofstream(folder / file) << value << '\n';
    };
    for (const char* card : {"226:0", "226:1"})
    {
        const bool used = std::string(card) == "226:1";
        write(card, "rps_act_freq_mhz", used ? "400" : "99");
        write(card, "rps_cur_freq_mhz", used ? "1250" : "98");
        write(card, "rps_max_freq_mhz", used ? "1250" : "97");
        write(card, "rps_RP0_freq_mhz", used ? "1250" : "97");
        for (const char* reason : {"status", "pl1", "thermal", "vr_tdc"})
            write(card, (std::string("throttle_reason_") + reason).c_str(), "0");
    }
    // A driver without these files, and one without the reasons.
    fs::create_directories(sys / "dev/char/226:2/gt/gt0");
    write("226:3", "rps_act_freq_mhz", "700");
    write("226:3", "rps_RP0_freq_mhz", "900");

    using Names = std::vector<std::string>;
    const profiler::GpuClockFiles files(sys, 226, 1);
    profiler::GpuClock clock = files.read();
    Require(files.available() && files.maximum_mhz() == 1250 && clock.known && clock.mhz == 400 &&
            clock.requested_mhz == 1250 && files.limit_names(clock).empty(),
        "wrong clock of the second card");
    write("226:1", "throttle_reason_status", "1");
    write("226:1", "throttle_reason_pl1", "1");
    write("226:1", "throttle_reason_vr_tdc", "1");
    write("226:1", "rps_act_freq_mhz", "0");
    clock = files.read();
    Require(clock.known && clock.mhz == 0 && files.limit_names(clock) == Names{"pl1", "vr_tdc"},
        "wrong reasons for a low clock");
    write("226:1", "throttle_reason_status", "0");
    write("226:1", "rps_max_freq_mhz", "800");
    Require(files.limit_names(files.read()) == Names{"maximum_lowered"}, "a lower maximum is not told");

    const profiler::GpuClockFiles without_reasons(sys, 226, 3);
    clock = without_reasons.read();
    Require(clock.known && clock.mhz == 700 && without_reasons.limit_names(clock).empty(),
        "a driver without reasons must still tell the clock");
    for (const int minor : {2, 9})
    {
        const profiler::GpuClockFiles missing(sys, 226, minor);
        Require(!missing.available() && !missing.read().known, "a clock without files");
    }

    // The sampler fills the history, and stops at once.
    profiler::FrameHistory& history = profiler::frame_history();
    const auto start = std::chrono::steady_clock::now();
    {
        const profiler::GpuClockSampler sampler(files);
        while (!history.gpu_clock().known && std::chrono::steady_clock::now() - start < std::chrono::seconds(10))
            std::this_thread::yield();
        history.begin_frame();
        history.begin_frame();
        history.begin_frame();
    }
    const std::vector<profiler::FrameTimes> frames = history.frames();
    Require(!frames.empty() && frames.back().gpu_clock.known && !history.gpu_clock().known,
        "the frames have no clock, or it stays without a sampler");
    fs::remove_all(sys);
#endif
}

void FolderNamesAreSafe()
{
    Require(capture_text(nullptr).empty() && capture_text("a") == "a", "unknown text is not empty");
    Require(capture_folder_name("2026-12-29_14-03-59", "l01_escape") == "2026-12-29_14-03-59_l01_escape",
        "wrong folder name");
    Require(capture_folder_name("t", "../a b") == "t_---a-b", "a level name can leave the folder");
}
} // namespace r5_frame_capture_tests

int R5FrameCaptureTests(int, char**)
{
    using namespace r5_frame_capture_tests;
    // The near planes of the world and of the hands.
    DepthBecomesDistance(.2f);
    DepthBecomesDistance(.005f);
    BrightPixelsDoNotHideTheOthers();
    AlphaIsAPictureOfItsOwn();
    DamagedImagesGiveNoPicture();
    NamesOfThePlayerAreHidden();
    JsonIsValid();
    HistoryKeepsTheLastFrames();
    GpuClockComesFromTheRightCard();
    FolderNamesAreSafe();
    return EXIT_SUCCESS;
}
