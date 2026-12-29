#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace xray::render::r5
{
// Decides which world textures without a user may go. Effects take the material
// of their texture for a single frame, so between two frames such a texture has
// no user although it is on the screen. What counts is therefore whether a level
// used it at all: each one keeps its textures until the player leaves it.
class R5TextureRetention
{
public:
    using Clock = std::chrono::steady_clock;
    // The objects of a level load after it. Until they have taken their textures
    // from the level before, none of those may go.
    static constexpr Clock::duration Delay = std::chrono::seconds(30);

    void set_delay(Clock::duration delay) noexcept { delay_ = delay; }
    // The number that a texture must keep each time it gets a user.
    std::uint64_t level() const noexcept { return level_; }
    void level_loaded(Clock::time_point now) noexcept { scan_ = now + delay_; }
    void level_unloaded() noexcept
    {
        ++level_;
        scan_.reset();
    }

    // True once for each level, when the textures of the last one may go.
    bool scan_due(Clock::time_point now) noexcept
    {
        if (!scan_ || now < *scan_)
            return false;
        scan_.reset();
        return true;
    }
    // Short memory takes everything without a user, also in the current level.
    bool expired(bool used, std::uint64_t last_level, bool memory_short) const noexcept
    {
        return !used && (memory_short || last_level != level_);
    }

private:
    Clock::duration delay_ = Delay;
    std::uint64_t level_ = 0;
    // Empty after the scan, and while no level is loaded.
    std::optional<Clock::time_point> scan_;
};

// Removes the entries for which drop returns true. Afterwards new_index[i] is
// where the entry i is now; for a removed one it has no meaning.
template <typename Entry, typename Drop>
void r5_remove_entries(
    std::vector<Entry>& entries, std::vector<std::size_t>& new_index, Drop&& drop)
{
    new_index.resize(entries.size());
    std::size_t kept = 0;
    for (std::size_t index = 0; index != entries.size(); ++index)
    {
        new_index[index] = kept;
        if (drop(entries[index]))
            continue;
        if (kept != index)
            entries[kept] = std::move(entries[index]);
        ++kept;
    }
    entries.erase(entries.begin() + static_cast<std::ptrdiff_t>(kept), entries.end());
}
} // namespace xray::render::r5
