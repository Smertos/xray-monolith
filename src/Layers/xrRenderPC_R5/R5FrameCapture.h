#pragma once

#include "R5VulkanCore.h"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Turns one frame into files that a person or an agent can read without the game.
// See docs/frame-capture.md. Nothing here needs the GPU or the game.
namespace xray::render::r5
{
// Which images of the render graph a capture contains. Those of a graph that does
// not have them are left out.
bool r5_capture_wants_image(std::string_view source) noexcept;

struct CapturePicture
{
    // RGBA, and opaque.
    std::vector<std::uint8_t> pixels;
    // The fourth channel in gray, or nothing if all its values are equal.
    std::vector<std::uint8_t> alpha;
    // The smallest and largest value of each channel before the conversion.
    std::vector<float> minimum;
    std::vector<float> maximum;
    // The value that is white in the picture.
    float white = 1.f;
    // What a value of the picture means.
    std::string meaning;
};

struct CaptureCamera
{
    float near_plane = .1f;
    float far_plane = 1000.f;
};

// Of a projection from Fmatrix::build_projection. The world has another near plane than
// the hands of the player, except in the first-person view of a car.
constexpr float near_plane_of(const float (&projection)[4][4]) noexcept
{
    return -projection[3][2] / projection[2][2];
}

// Returns no pixels if the image has another size than its format needs.
CapturePicture convert_capture_image(const CapturedImage& image, const CaptureCamera& camera);

// The engine has null for text that is not known yet, for example the name of a level
// that begins to load.
constexpr std::string_view capture_text(const char* text) noexcept
{
    return text ? std::string_view(text) : std::string_view();
}

// Replaces what identifies the player: the names and folders that are not empty.
class CapturePrivacy final
{
public:
    void hide(std::string text, std::string replacement);
    std::string clean(std::string_view text) const;

private:
    struct Rule
    {
        std::string text;
        std::string replacement;
    };
    std::vector<Rule> rules_; // The longest text first.
};

// Writes JSON with one member per line. The caller keeps the order of the calls
// valid. All strings go through the privacy rules.
class CaptureJson final
{
public:
    explicit CaptureJson(const CapturePrivacy& privacy) : privacy_(privacy) {}

    void begin_object(std::string_view key = {}) { open(key, '{'); }
    void end_object() { close('}'); }
    void begin_array(std::string_view key = {}) { open(key, '['); }
    void end_array() { close(']'); }
    void text(std::string_view key, std::string_view value);
    void number(std::string_view key, double value);
    void integer(std::string_view key, std::int64_t value);
    void boolean(std::string_view key, bool value);
    void null(std::string_view key);
    void numbers(std::string_view key, std::span<const float> values);
    // Members of the objects inside this one stay on one line.
    void compact(bool on) { compact_ = on; }

    const std::string& result() const noexcept { return result_; }

private:
    void member(std::string_view key);
    void open(std::string_view key, char bracket);
    void close(char bracket);
    void append_text(std::string_view value);
    void append_number(double value);

    const CapturePrivacy& privacy_;
    std::string result_;
    std::size_t depth_ = 0;
    bool first_ = true;
    bool compact_ = false;
};

// A folder name such as 2026-12-29_14-03-59_l01_escape. The level can be empty.
std::string capture_folder_name(std::string_view time, std::string_view level);
} // namespace xray::render::r5
