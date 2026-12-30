#include "R5BenchmarkPlan.h"

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <system_error>
#include <utility>

namespace xray::render::r5
{
namespace
{
std::string_view first_word(std::string_view& rest)
{
    const std::size_t end = std::min(rest.find(' '), rest.size());
    const std::string_view word = rest.substr(0, end);
    rest.remove_prefix(std::min(end + 1, rest.size()));
    return word;
}

template <typename Number>
bool read_number(std::string_view text, Number& number)
{
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
    return error == std::errc() && end == text.data() + text.size() && number >= 0;
}
} // namespace

bool parse_r5_benchmark_plan(std::string_view text, R5BenchmarkPlan& plan, std::string& error)
{
    plan = {};
    const auto read_line = [&plan](std::string_view line)
    {
        const std::string_view statement = first_word(line);
        if (statement == "output")
            plan.output = line;
        else if (statement == "seconds")
            return read_number(line, plan.seconds);
        else if (statement == "settle")
            return read_number(line, plan.settle_seconds);
        else if (statement == "warm")
            return read_number(line, plan.warm_frames);
        else if (statement == "measure")
            return read_number(line, plan.measured_frames) && plan.measured_frames != 0;
        else if (statement == "view")
            plan.views.push_back({.name = std::string(line)});
        else if (statement == "run" && !plan.views.empty())
        {
            R5BenchmarkCommand& command = plan.views.back().commands.emplace_back();
            const std::string_view seconds = first_word(line);
            command.text = line;
            return read_number(seconds, command.seconds);
        }
        else if (statement == "variant")
            plan.variants.push_back({.name = std::string(line)});
        else if (statement == "folder" && !plan.variants.empty())
            plan.variants.back().folder = line;
        else if (statement == "set" && !plan.variants.empty())
            plan.variants.back().settings.emplace_back(line);
        else
            return false;
        return !line.empty();
    };
    for (std::size_t begin = 0, number = 1; begin < text.size(); ++number)
    {
        const std::size_t end = std::min(text.find('\n', begin), text.size());
        const std::string_view line = text.substr(begin, end - begin);
        begin = end + 1;
        if (!line.empty() && !read_line(line))
        {
            error = "line " + std::to_string(number) + " is not valid: " + std::string(line);
            return false;
        }
    }
    if (plan.output.empty() || plan.views.empty() || plan.variants.empty())
    {
        error = "it needs an output, a view and a variant";
        return false;
    }
    return true;
}

R5PictureDifference compare_r5_pictures(
    std::span<const std::uint8_t> first, std::span<const std::uint8_t> second)
{
    R5PictureDifference result;
    if (first.size() != second.size() || first.empty())
        return result;
    result.picture.resize(first.size());
    std::uint64_t sum = 0;
    std::size_t changed = 0;
    const std::size_t pixels = first.size() / 4;
    for (std::size_t pixel = 0; pixel != pixels; ++pixel)
    {
        int largest = 0;
        for (std::size_t index = pixel * 4; index != pixel * 4 + 3; ++index)
        {
            const int difference = std::abs(first[index] - second[index]);
            largest = std::max(largest, difference);
            sum += static_cast<std::uint64_t>(difference);
            result.picture[index] = static_cast<std::uint8_t>(std::min(difference * 8, 255));
        }
        result.picture[pixel * 4 + 3] = 255;
        result.largest = std::max(result.largest, largest);
        changed += largest > 2;
    }
    result.mean = static_cast<double>(sum) / static_cast<double>(pixels * 3);
    result.changed = static_cast<double>(changed) / static_cast<double>(pixels);
    return result;
}
} // namespace xray::render::r5
