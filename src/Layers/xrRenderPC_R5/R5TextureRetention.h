#pragma once

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

namespace xray::render::r5
{
// Decides when a world texture that no material uses any more may go. A level
// change drops all users first, and the next level takes back what it shares, so
// unused textures wait until the new level and its objects have had time to load.
class R5TextureRetention
{
public:
    using Clock = std::chrono::steady_clock;
    static constexpr Clock::duration Delay = std::chrono::seconds(30);

    struct Use
    {
        // When a scan first saw the texture without a user.
        std::optional<Clock::time_point> unused_since;
    };

    void set_delay(Clock::duration delay) noexcept { delay_ = delay; }
    // How often a scan makes sense.
    Clock::duration scan_interval() const noexcept
    {
        return std::min<Clock::duration>(delay_, std::chrono::seconds(1));
    }

    void level_loaded(Clock::time_point now) noexcept { level_loaded_ = now; }
    void level_unloaded() noexcept { level_loaded_.reset(); }

    // Call it for every texture in each scan.
    bool expired(Use& use, bool used, bool memory_short, Clock::time_point now) const noexcept
    {
        if (used)
        {
            use.unused_since.reset();
            return false;
        }
        if (memory_short)
            return true;
        if (!level_loaded_)
            return false;
        if (!use.unused_since || *use.unused_since < *level_loaded_)
            use.unused_since = now;
        return now - *use.unused_since >= delay_;
    }

private:
    Clock::duration delay_ = Delay;
    // Empty while no level is loaded.
    std::optional<Clock::time_point> level_loaded_;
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
