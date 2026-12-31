#include "R5FrameCapture.h"

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <cmath>
#include <cstring>
#include <limits>

namespace xray::render::r5
{
bool r5_capture_wants_image(std::string_view source) noexcept
{
    // The copies, blurs and overlays between these only cost memory and time.
    static constexpr std::array<std::string_view, 10> wanted = {
        "gameplay_rigid.albedo", "gameplay_rigid.normal", "gameplay_rigid.material",
        "gameplay_near_solid_depth.depth", "gameplay_sun_shadow_opaque0.depth",
        "gameplay_sun_shadow_opaque1.depth", "gameplay_sun_shadow_opaque2.depth",
        "gameplay_local_shadow_clear.depth",
        "gameplay_lighting.sceneColor", "gameplay_pda.color"};
    return std::ranges::contains(wanted, source);
}

namespace
{
// IEEE 754 half precision.
float half_to_float(std::uint16_t half) noexcept
{
    const std::uint32_t sign = (half & 0x8000u) << 16;
    const std::uint32_t exponent = (half >> 10) & 0x1fu;
    const std::uint32_t mantissa = half & 0x3ffu;
    if (exponent == 0)
        return std::bit_cast<float>(sign | 0x3f800000u) * static_cast<float>(mantissa) * 0x1p-24f;
    if (exponent == 31)
        return std::bit_cast<float>(sign | 0x7f800000u | (mantissa << 13));
    return std::bit_cast<float>(sign | ((exponent + 112) << 23) | (mantissa << 13));
}

std::uint8_t to_byte(float value) noexcept
{
    // Also turns NaN into black.
    return value > 0.f ? static_cast<std::uint8_t>(std::min(value, 1.f) * 255.f + .5f) : 0;
}

struct Range
{
    float minimum = std::numeric_limits<float>::infinity();
    float maximum = -std::numeric_limits<float>::infinity();

    void add(float value) noexcept
    {
        if (!std::isfinite(value))
            return;
        minimum = std::min(minimum, value);
        maximum = std::max(maximum, value);
    }
    void store(CapturePicture& picture) const
    {
        const bool empty = minimum > maximum;
        picture.minimum.push_back(empty ? 0.f : minimum);
        picture.maximum.push_back(empty ? 0.f : maximum);
    }
};

void convert_depth(const CapturedImage& image, const CaptureCamera& camera, CapturePicture& picture)
{
    const std::size_t count = std::size_t{image.extent.width} * image.extent.height;
    std::vector<float> values(count);
    std::memcpy(values.data(), image.bytes.data(), count * sizeof(float));
    Range range;
    for (const float value : values)
        range.add(value);
    range.store(picture);

    // Almost all depths of a perspective view are close to one, so the picture
    // shows the distance instead. The view of a lamp has other planes, but near
    // and far keep their order.
    const bool scene = image.source == "gameplay_near_solid_depth.depth";
    if (scene)
    {
        const float n = camera.near_plane;
        const float f = camera.far_plane;
        for (float& value : values)
            value = value >= 1.f ? f : n * f / (f - value * (f - n));
        picture.white = std::min(f, 200.f);
        picture.meaning = "distance from the camera plane in meters";
    }
    else
        picture.meaning = "depth of the shadow map, white is far or empty";
    for (std::size_t pixel = 0; pixel != count; ++pixel)
    {
        const std::uint8_t value = to_byte(values[pixel] / picture.white);
        std::fill_n(&picture.pixels[pixel * 4], 3, value);
    }
}

void convert_bytes(const CapturedImage& image, bool bgra, CapturePicture& picture)
{
    const auto* source = reinterpret_cast<const std::uint8_t*>(image.bytes.data());
    std::array<Range, 4> ranges;
    const std::size_t count = picture.pixels.size() / 4;
    for (std::size_t pixel = 0; pixel != count; ++pixel)
    {
        for (std::size_t channel = 0; channel != 4; ++channel)
        {
            const std::size_t from = bgra && channel != 3 ? 2 - channel : channel;
            const std::uint8_t value = source[pixel * 4 + from];
            ranges[channel].add(static_cast<float>(value) / 255.f);
            (channel == 3 ? picture.alpha[pixel] : picture.pixels[pixel * 4 + channel]) = value;
        }
    }
    for (const Range& range : ranges)
        range.store(picture);
    picture.meaning = "stored values";
}

// The two coordinates of the normals.
void convert_normals(const CapturedImage& image, CapturePicture& picture)
{
    std::array<Range, 2> ranges;
    std::vector<std::uint16_t> halves(image.bytes.size() / sizeof(std::uint16_t));
    std::memcpy(halves.data(), image.bytes.data(), image.bytes.size());
    for (std::size_t index = 0; index != halves.size(); ++index)
    {
        const float value = half_to_float(halves[index]);
        ranges[index % 2].add(value);
        picture.pixels[index / 2 * 4 + index % 2] = to_byte(value * .5f + .5f);
        picture.pixels[index / 2 * 4 + 2] = 0;
    }
    for (const Range& range : ranges)
        range.store(picture);
    picture.meaning = "stored values, -1 is black and 1 is white";
}

void convert_half_floats(const CapturedImage& image, CapturePicture& picture)
{
    const std::size_t count = picture.pixels.size() / 4;
    std::vector<std::uint16_t> halves(count * 4);
    std::memcpy(halves.data(), image.bytes.data(), image.bytes.size());
    std::vector<float> values(count * 4);
    std::ranges::transform(halves, values.begin(), half_to_float);

    std::array<Range, 4> ranges;
    std::vector<float> brightest;
    brightest.reserve(count);
    for (std::size_t pixel = 0; pixel != count; ++pixel)
    {
        for (std::size_t channel = 0; channel != 4; ++channel)
            ranges[channel].add(values[pixel * 4 + channel]);
        const float value = std::max({values[pixel * 4], values[pixel * 4 + 1], values[pixel * 4 + 2]});
        if (std::isfinite(value))
            brightest.push_back(value);
    }
    for (const Range& range : ranges)
        range.store(picture);
    if (!brightest.empty())
    {
        // A few pixels of the sun or a muzzle flash must not make the rest black.
        const auto limit = brightest.begin() + static_cast<std::ptrdiff_t>(brightest.size() * 99 / 100);
        std::ranges::nth_element(brightest, limit);
        picture.white = std::max(1.f, *limit);
    }
    for (std::size_t pixel = 0; pixel != count; ++pixel)
    {
        for (std::size_t channel = 0; channel != 3; ++channel)
            picture.pixels[pixel * 4 + channel] = to_byte(values[pixel * 4 + channel] / picture.white);
        picture.alpha[pixel] = to_byte(values[pixel * 4 + 3]);
    }
    picture.meaning = "stored values divided by white";
}
} // namespace

CapturePicture convert_capture_image(const CapturedImage& image, const CaptureCamera& camera)
{
    const std::size_t count = std::size_t{image.extent.width} * image.extent.height;
    const std::size_t pixel_size = r5_capture_pixel_size(image.format);
    CapturePicture picture;
    if (count == 0 || pixel_size == 0 || image.bytes.size() != count * pixel_size)
        return picture;

    picture.pixels.assign(count * 4, 255);
    if (image.format == VK_FORMAT_D32_SFLOAT)
    {
        convert_depth(image, camera, picture);
        return picture;
    }
    if (image.format == VK_FORMAT_R16G16_SFLOAT)
    {
        convert_normals(image, picture);
        return picture;
    }
    picture.alpha.resize(count);
    if (image.format == VK_FORMAT_R16G16B16A16_SFLOAT)
        convert_half_floats(image, picture);
    else
    {
        convert_bytes(image, image.format == VK_FORMAT_B8G8R8A8_UNORM ||
            image.format == VK_FORMAT_B8G8R8A8_SRGB, picture);
    }
    if (std::ranges::adjacent_find(picture.alpha, std::ranges::not_equal_to{}) == picture.alpha.end())
        picture.alpha.clear();
    return picture;
}

void CapturePrivacy::hide(std::string text, std::string replacement)
{
    // A single letter or a folder such as "/" is part of ordinary text.
    if (text.size() < 2)
        return;
    rules_.push_back({std::move(text), std::move(replacement)});
    std::ranges::stable_sort(rules_, std::ranges::greater{}, [](const Rule& rule) { return rule.text.size(); });
}

std::string CapturePrivacy::clean(std::string_view text) const
{
    const auto letter = [](char value) {
        return (value >= '0' && value <= '9') || (value >= 'a' && value <= 'z') ||
            (value >= 'A' && value <= 'Z') || (static_cast<unsigned char>(value) & 0x80U) != 0;
    };
    const auto lower = [](char value) {
        return value >= 'A' && value <= 'Z' ? static_cast<char>(value + 32) : value;
    };
    std::string result;
    result.reserve(text.size());
    for (std::size_t at = 0; at < text.size();)
    {
        const std::string_view rest = text.substr(at);
        // A name inside a longer word is another word. The engine changes the case
        // of file names.
        const auto rule = std::ranges::find_if(rules_, [&](const Rule& candidate) {
            const std::string& hidden = candidate.text;
            return rest.size() >= hidden.size() &&
                std::ranges::equal(rest.substr(0, hidden.size()), hidden, {}, lower, lower) &&
                (at == 0 || !letter(hidden.front()) || !letter(text[at - 1])) &&
                (rest.size() == hidden.size() || !letter(hidden.back()) || !letter(rest[hidden.size()]));
        });
        if (rule != rules_.end())
        {
            result += rule->replacement;
            at += rule->text.size();
        }
        else
            result += text[at++];
    }
    return result;
}

void CaptureJson::member(std::string_view key)
{
    if (!first_)
        result_ += compact_ && depth_ > 2 ? ", " : ",";
    if (depth_ != 0 && !(compact_ && depth_ > 2))
    {
        result_ += '\n';
        result_.append(depth_ * 2, ' ');
    }
    first_ = false;
    if (!key.empty())
    {
        // Our own word, also if it is the name of the player.
        ((result_ += '"') += key) += "\": ";
    }
}

void CaptureJson::open(std::string_view key, char bracket)
{
    member(key);
    result_ += bracket;
    ++depth_;
    first_ = true;
}

void CaptureJson::close(char bracket)
{
    const bool one_line = compact_ && depth_ > 2;
    --depth_;
    if (!first_ && !one_line)
    {
        result_ += '\n';
        result_.append(depth_ * 2, ' ');
    }
    result_ += bracket;
    first_ = false;
}

void CaptureJson::append_text(std::string_view value)
{
    static constexpr char digits[] = "0123456789abcdef";
    result_ += '"';
    for (const char character : privacy_.clean(value))
    {
        const auto byte = static_cast<unsigned char>(character);
        if (character == '"' || character == '\\')
            (result_ += '\\') += character;
        else if (byte < 0x20 || byte >= 0x7f)
        {
            // The game stores text in a Windows code page, which is not valid JSON.
            result_ += "\\u00";
            result_ += digits[byte >> 4];
            result_ += digits[byte & 15];
        }
        else
            result_ += character;
    }
    result_ += '"';
}

void CaptureJson::append_number(double value)
{
    if (!std::isfinite(value))
    {
        result_ += "null";
        return;
    }
    std::array<char, 64> buffer;
    const auto end = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value, std::chars_format::general, 6);
    result_.append(buffer.data(), end.ptr);
}

void CaptureJson::text(std::string_view key, std::string_view value)
{
    member(key);
    append_text(value);
}

void CaptureJson::number(std::string_view key, double value)
{
    member(key);
    append_number(value);
}

void CaptureJson::integer(std::string_view key, std::int64_t value)
{
    member(key);
    result_ += std::to_string(value);
}

void CaptureJson::boolean(std::string_view key, bool value)
{
    member(key);
    result_ += value ? "true" : "false";
}

void CaptureJson::null(std::string_view key)
{
    member(key);
    result_ += "null";
}

void CaptureJson::numbers(std::string_view key, std::span<const float> values)
{
    member(key);
    result_ += '[';
    for (std::size_t index = 0; index != values.size(); ++index)
    {
        if (index != 0)
            result_ += ", ";
        append_number(values[index]);
    }
    result_ += ']';
}

std::string capture_folder_name(std::string_view time, std::string_view level)
{
    std::string name(time);
    if (!level.empty())
        (name += '_') += level;
    for (char& character : name)
    {
        const bool allowed = (character >= '0' && character <= '9') || (character >= 'a' && character <= 'z') ||
            (character >= 'A' && character <= 'Z') || character == '-' || character == '_';
        if (!allowed)
            character = '-';
    }
    return name;
}
} // namespace xray::render::r5
