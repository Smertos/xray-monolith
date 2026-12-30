#include "R5FrameCapture.h"
#include "../../src/xrProfiler/FrameHistory.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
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
    const CapturePicture picture = convert_capture_image(Image<float>("gameplay_rigid.depth",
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
    {"row": 0, "values": [1, 2.5]},
    {"row": 1, "values": [1, 2.5]}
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
    for (std::size_t frame = 0; frame != count; ++frame)
    {
        history.add(profiler::Phase::Physics, 2.);
        history.add(profiler::Phase::Physics, 3.);
        if (frame == count - 7)
            history.set_loading();
        now += frame == count - 5 ? 80ms : 10ms;
        history.begin_frame(now);
        // The GPU ends two frames later.
        if (frame >= 2)
            history.set_gpu_time(first + static_cast<std::uint32_t>(frame) - 2, 7.);
    }
    const std::vector<profiler::FrameTimes> frames = history.frames();
    Require(frames.size() == profiler::FrameHistory::Capacity, "the history has a wrong length");
    const auto slowest = std::ranges::max_element(frames, {}, &profiler::FrameTimes::total_ms);
    Require(slowest == frames.end() - 5 && std::abs(slowest->total_ms - 80.f) < .01f,
        "the stutter is missing or at the wrong place");
    Require(slowest->phase_ms[static_cast<std::size_t>(profiler::Phase::Physics)] == 5.f &&
            slowest->gpu_ms == 7.f && frames.back().gpu_ms < 0.f,
        "a frame has the times of another one");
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
    FolderNamesAreSafe();
    return EXIT_SUCCESS;
}
