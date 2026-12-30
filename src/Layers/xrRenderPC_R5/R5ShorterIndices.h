#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <thread>
#include <vector>

// Trunks of far trees have thousands of triangles for a few pixels. These are shorter index
// lists for the same vertices, so that a far trunk needs fewer triangles and nothing else
// changes: the vertices, the bounds and the material stay.
namespace xray::render::r5
{
struct R5ShorterIndexSource
{
    std::vector<std::array<float, 3>> positions;
    std::vector<std::array<float, 2>> texcoords;
    std::vector<std::uint16_t> indices;
};

// How far a vertex that is left out can be from the surface that remains, in units of the
// mesh. Loose pieces with a smaller radius are left out as well.
inline constexpr std::array<float, 5> R5ShorterIndexErrors = {.02f, .04f, .07f, .12f, .2f};
using R5ShorterIndexLists = std::array<std::vector<std::uint16_t>, R5ShorterIndexErrors.size()>;

// Collapses edges, the cheapest first. A list is empty if nothing is left at its error. There
// are none if the source is not valid or "stop" is set.
std::optional<R5ShorterIndexLists> r5_shorter_index_lists(
    const R5ShorterIndexSource& source, const std::atomic<bool>& stop);

// Makes the lists of a level while it loads and runs.
class R5ShorterIndexBuilder final
{
public:
    explicit R5ShorterIndexBuilder(std::vector<R5ShorterIndexSource> sources);
    // Does not wait for the rest of the work.
    ~R5ShorterIndexBuilder();
    R5ShorterIndexBuilder(const R5ShorterIndexBuilder&) = delete;
    R5ShorterIndexBuilder& operator=(const R5ShorterIndexBuilder&) = delete;

    bool finished() const noexcept { return finished_.load(std::memory_order_acquire); }
    // One for each source. Only when finished.
    const std::vector<std::optional<R5ShorterIndexLists>>& lists() const noexcept { return lists_; }

private:
    std::vector<R5ShorterIndexSource> sources_;
    std::vector<std::optional<R5ShorterIndexLists>> lists_;
    std::atomic<bool> stop_ = false;
    std::atomic<bool> finished_ = false;
    std::thread thread_;
};

// The list for an error that nobody sees, where 0 is the whole mesh and 1 the first list.
// "current" is the choice of the frame before: a coarser one needs some more room, so that
// a camera at the limit does not change it in each frame. The same error always keeps what
// it has chosen.
constexpr std::uint8_t r5_choose_shorter_indices(std::uint8_t current, float allowed_error) noexcept
{
    while (current != 0 && R5ShorterIndexErrors[current - 1U] > allowed_error)
        --current;
    while (current != R5ShorterIndexErrors.size() && R5ShorterIndexErrors[current] <= allowed_error * .9f)
        ++current;
    return current;
}
} // namespace xray::render::r5
