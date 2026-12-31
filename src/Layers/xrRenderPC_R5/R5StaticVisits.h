#pragma once

#include <cstdint>

namespace xray::render::r5
{
// The level visuals that this frame has already queued. The camera walks the
// level, and so does each light that needs casters outside the camera view.
class R5StaticVisits
{
public:
    // Each visual keeps its own.
    struct Mark
    {
        std::uint64_t frame = 0;
        bool shadows = false;
    };

    void next_frame() noexcept { ++frame_; }

    // Returns whether this is the first visit of the frame. Far from the camera, small things have
    // no shadow. If the visual has come in like that, the first visit with shadows counts, too.
    bool mark(Mark& mark, bool shadows) const noexcept
    {
        const bool visited = mark.frame == frame_;
        const bool first_visit = !visited || (shadows && !mark.shadows);
        mark = {frame_, shadows || (visited && mark.shadows)};
        return first_visit;
    }

    // Queues the billboard of an LOD once, and walks the children in every pass:
    // a pass leaves out the children outside its own view. They have marks of
    // their own. An LOD that is not level geometry passes null and has no mark.
    template <typename AddBillboard, typename WalkChildren>
    bool visit_lod(Mark* lod, bool shows_billboard, bool shows_children,
        AddBillboard add_billboard, WalkChildren walk_children) const
    {
        if (shows_billboard && (!lod || mark(*lod, false)) && !add_billboard())
            return false;
        if (shows_children)
            walk_children();
        return true;
    }

private:
    std::uint64_t frame_ = 1;
};
} // namespace xray::render::r5
