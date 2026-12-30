#pragma once

#include <cstdint>
#include <unordered_map>

namespace xray::render::r5
{
// The level visuals that this frame has already queued. The camera walks the
// level, and so does each light that needs casters outside the camera view.
class R5StaticVisits
{
public:
    void next_frame() noexcept
    {
        if (++frame_ == 0)
            clear();
    }

    void clear() noexcept
    {
        marks_.clear();
        frame_ = 1;
    }

    // Returns false without memory for the mark. Far from the camera, small things have no
    // shadow. If the visual has come in like that, the first visit with shadows counts, too.
    bool mark(const void* visual, bool shadows, bool& first_visit) noexcept
    {
        try
        {
            const auto [entry, inserted] = marks_.try_emplace(visual, Mark{frame_, shadows});
            Mark& mark = entry->second;
            first_visit = inserted || mark.frame != frame_ || (shadows && !mark.shadows);
            mark = {frame_, shadows || (mark.frame == frame_ && mark.shadows)};
            return true;
        }
        catch (...)
        {
            first_visit = false;
            return false;
        }
    }

    // Queues the billboard of an LOD once, and walks the children in every pass:
    // a pass leaves out the children outside its own view. They have marks of
    // their own. An LOD that is not level geometry passes null and has no mark.
    template <typename AddBillboard, typename WalkChildren>
    bool visit_lod(const void* lod, bool shows_billboard, bool shows_children,
        AddBillboard add_billboard, WalkChildren walk_children)
    {
        bool first_visit = true;
        if (shows_billboard && lod && !mark(lod, false, first_visit))
            return false;
        if (shows_billboard && first_visit && !add_billboard())
            return false;
        if (shows_children)
            walk_children();
        return true;
    }

private:
    struct Mark
    {
        std::uint64_t frame;
        bool shadows;
    };
    std::unordered_map<const void*, Mark> marks_;
    std::uint64_t frame_ = 1;
};
} // namespace xray::render::r5
