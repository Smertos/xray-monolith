#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// The parts of the benchmark that need neither the GPU nor the game. See docs/benchmark.md.
namespace xray::render::r5
{
struct R5BenchmarkCommand
{
    // Since the view began.
    double seconds = 0;
    std::string text;
};

struct R5BenchmarkView
{
    std::string name;
    std::vector<R5BenchmarkCommand> commands;
};

struct R5BenchmarkVariant
{
    std::string name;
    // Its files replace those with the same path in gamedata/shaders. Can be empty.
    std::string folder;
    std::vector<std::string> settings;
};

struct R5BenchmarkPlan
{
    std::string output;
    // For the measurements of all views together.
    double seconds = 140;
    // How long the game runs before a view is frozen.
    double settle_seconds = 4;
    std::uint32_t warm_frames = 20;
    std::uint32_t measured_frames = 20;
    std::vector<R5BenchmarkView> views;
    // The others are compared with the first one.
    std::vector<R5BenchmarkVariant> variants;
};

// One statement per line, as tools/bench/bench.py writes them. False for a plan that
// cannot run; error then names the line.
bool parse_r5_benchmark_plan(std::string_view text, R5BenchmarkPlan& plan, std::string& error);

struct R5PictureDifference
{
    // Of the red, green and blue values from 0 to 255.
    int largest = 0;
    double mean = 0;
    // The share of pixels with a difference of more than 2.
    double changed = 0;
    // RGBA, eight times brighter than the difference.
    std::vector<std::uint8_t> picture;
};

// Both have four bytes per pixel and the same size.
R5PictureDifference compare_r5_pictures(
    std::span<const std::uint8_t> first, std::span<const std::uint8_t> second);
} // namespace xray::render::r5
