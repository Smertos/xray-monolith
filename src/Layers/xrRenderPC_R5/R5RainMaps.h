#pragma once

#include <array>
#include <cstdint>
#include <optional>

namespace xray::render::r5
{
// The map of what lies open to the rain, seen from straight above. R4 draws it around
// the view in every frame. Here it is fixed to the world: a cell is drawn when it comes
// near the camera, and stays. The map repeats, so that a cell keeps its place in it.
class R5WetMap final
{
public:
    static constexpr int Cells = 4; // Along x and along z.
    static constexpr float CellExtent = 24.f;
    // A frame without a new cell draws the oldest one again in this interval, because
    // textures arrive late and trees change with the distance.
    static constexpr std::uint32_t RefreshInterval = 16;

    struct Cell
    {
        int x = 0;
        int z = 0;
        bool operator==(const Cell&) const = default;
    };

    // Returns the cell that this frame has to draw. The count of drawn frames tells
    // whether the last one was lost.
    std::optional<Cell> advance(float camera_x, float camera_z, std::uint64_t drawn_frames);
    // The cell with the smallest coordinates.
    Cell first() const noexcept { return first_; }
    // A bit for each place in the map that holds the cell of now.
    std::uint32_t valid_places() const noexcept;
    static constexpr int place(int coordinate) noexcept { return coordinate & (Cells - 1); }
    void clear() noexcept { *this = {}; }

private:
    struct Place
    {
        Cell cell;
        bool valid = false;
        std::uint32_t drawn = 0;
    };
    Place& place_of(const Cell& cell) noexcept
    {
        return places_[place(cell.z) * Cells + place(cell.x)];
    }

    std::array<Place, Cells * Cells> places_;
    Cell first_;
    bool started_ = false;
    std::optional<Cell> last_;
    std::uint32_t frame_ = 0;
    std::uint64_t drawn_frames_ = 0;
};

// The map along the falling drops. It ends drops at what they hit, so that a small error
// of its place and direction does not show.
class R5DropMap final
{
public:
    static constexpr float Extent = 80.f;
    static constexpr float Margin = 4.f;
    static constexpr float DirectionCosine = .9962f; // 5 degrees.
    static constexpr std::uint32_t MaximumAge = 64;

    // Whether this frame has to draw the map again, for the given camera and direction.
    bool advance(const std::array<float, 3>& camera, const std::array<float, 3>& direction,
        std::uint64_t drawn_frames);
    void clear() noexcept { *this = {}; }

private:
    std::array<float, 3> camera_ = {};
    std::array<float, 3> direction_ = {};
    bool valid_ = false;
    std::uint32_t age_ = 0;
    std::uint64_t drawn_frames_ = 0;
};
} // namespace xray::render::r5
