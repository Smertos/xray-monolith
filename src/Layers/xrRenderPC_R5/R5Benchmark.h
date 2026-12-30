#pragma once

#include "R5BenchmarkPlan.h"
#include "R5RenderGraphRuntime.h"

#include "../../xrEngine/IInputReceiver.h"
#include "../../xrEngine/pure.h"

#include <chrono>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

class R5RenderInterface;

namespace xray::render::r5
{
class R5ShaderCache;
class VulkanCore;

// Measures variants of the render graph in frozen views of a saved game, in turns, writes
// the times and pictures, and ends the game. See docs/benchmark.md.
class R5Benchmark final : public IInputReceiver, public pureFrame
{
public:
    // Nothing without -r5-bench on the command line.
    static std::unique_ptr<R5Benchmark> create(std::vector<R5RenderGraphBuiltin> builtins);
    ~R5Benchmark();

    // Between two frames. in_game means that the last one showed the game.
    void frame_ended(VulkanCore& core, R5RenderInterface& renderer, R5ShaderCache& cache, bool in_game);
    // What the core has to use, or nothing for the graph of the game.
    const R5LoadedRenderGraph* graph() const noexcept;
    // What the screen shows, except on the pictures that are compared.
    std::string_view notice() const noexcept;

    void _BCL OnFrame() override;
    void IR_OnKeyboardPress(int key) override;

private:
    using Clock = std::chrono::steady_clock;
    enum class State { Waiting, Settling, Measuring, Ended };
    struct Variant
    {
        std::unique_ptr<R5RenderGraphRuntime> graph;
        std::string error;
    };
    struct Turn
    {
        std::size_t variant = 0;
        std::uint32_t round = 0;
        std::vector<float> frame_ms;
        std::vector<float> gpu_ms;
        std::vector<float> gpu_mhz;
        std::uint16_t gpu_limits = 0;
        std::map<std::string, std::vector<float>, std::less<>> node_ms;
    };
    struct Picture
    {
        std::size_t variant = 0;
        R5PictureDifference difference;
    };
    struct View
    {
        std::vector<Turn> turns;
        std::vector<Picture> pictures;
    };

    R5Benchmark(R5BenchmarkPlan plan, std::vector<R5RenderGraphBuiltin> builtins);
    void start(VulkanCore& core, R5ShaderCache& cache);
    void load_graph(std::size_t index, VulkanCore& core, R5ShaderCache& cache);
    void begin_view(VulkanCore& core);
    void settle(VulkanCore& core, R5RenderInterface& renderer);
    void next_turn(VulkanCore& core, R5RenderInterface& renderer);
    bool begin_turn(VulkanCore& core, R5RenderInterface& renderer, std::size_t variant);
    void measure(VulkanCore& core, R5RenderInterface& renderer);
    void add_sample(const VulkanCore& core, double frame_ms);
    void take_picture(VulkanCore& core);
    void freeze(bool frozen);
    void apply_settings(std::size_t variant);
    void restore_settings();
    const R5BenchmarkView& view() const { return plan_.views[views_.size() - 1]; }
    void fail_variant(std::size_t variant, std::string error);
    void write(const VulkanCore& core, std::string_view end) const;
    void end(const VulkanCore& core, std::string_view reason);

    const R5BenchmarkPlan plan_;
    const std::vector<R5RenderGraphBuiltin> builtins_;
    State state_ = State::Waiting;
    bool stop_ = false;
    std::vector<Variant> variants_;
    std::vector<View> views_; // The last one is the current one.
    std::vector<std::pair<std::string, std::string>> changed_settings_;
    Clock::time_point view_begin_ = {};
    Clock::time_point frame_end_ = {};
    std::uint32_t frame_ = 0; // Of the view while it settles, then of the turn.
    std::size_t command_ = 0;
    std::uint32_t round_ = 0;
    std::size_t step_ = 0; // In the round.
    std::size_t active_variant_ = 0;
    bool picture_requested_ = false;
    std::vector<std::uint8_t> baseline_picture_;
    std::string notice_;
};
} // namespace xray::render::r5
