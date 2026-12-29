#include "R5RainMaps.h"

#include <algorithm>
#include <cmath>

namespace xray::render::r5
{
std::optional<R5WetMap::Cell> R5WetMap::advance(
    float camera_x, float camera_z, std::uint64_t drawn_frames)
{
    if (last_ && drawn_frames == drawn_frames_)
        place_of(*last_).valid = false;
    last_.reset();
    drawn_frames_ = drawn_frames;
    ++frame_;

    // The camera is in the middle, but a small step back must not bring back the cells
    // that have just gone.
    const float x = camera_x / CellExtent;
    const float z = camera_z / CellExtent;
    const auto follow = [this](int& first, float camera) {
        constexpr float Half = Cells / 2;
        if (!started_ || std::abs(camera - static_cast<float>(first) - Half) > .75f)
            first = static_cast<int>(std::floor(camera - Half + .5f));
    };
    follow(first_.x, x);
    follow(first_.z, z);
    started_ = true;

    float nearest = 0.f;
    for (int index = 0; index != Cells * Cells; ++index)
    {
        const Cell cell = {first_.x + index % Cells, first_.z + index / Cells};
        const Place& place = place_of(cell);
        const float distance = std::hypot(static_cast<float>(cell.x) + .5f - x,
            static_cast<float>(cell.z) + .5f - z);
        if ((!place.valid || place.cell != cell) && (!last_ || distance < nearest))
        {
            last_ = cell;
            nearest = distance;
        }
    }
    if (!last_ && frame_ % RefreshInterval == 0)
    {
        last_ = std::ranges::min_element(places_, {}, [this](const Place& place) {
            return static_cast<std::int32_t>(place.drawn - frame_); })->cell;
    }
    if (last_)
        place_of(*last_) = {*last_, true, frame_};
    return last_;
}

std::uint32_t R5WetMap::valid_places() const noexcept
{
    std::uint32_t result = 0;
    for (std::size_t index = 0; index != places_.size(); ++index)
    {
        const Place& place = places_[index];
        const int x = place.cell.x - first_.x;
        const int z = place.cell.z - first_.z;
        if (place.valid && x >= 0 && x < Cells && z >= 0 && z < Cells)
            result |= 1U << index;
    }
    return result;
}

bool R5DropMap::advance(const std::array<float, 3>& camera,
    const std::array<float, 3>& direction, std::uint64_t drawn_frames)
{
    const float distance = std::hypot(
        camera[0] - camera_[0], camera[1] - camera_[1], camera[2] - camera_[2]);
    const float cosine = direction[0] * direction_[0] + direction[1] * direction_[1] +
        direction[2] * direction_[2];
    const bool lost = drawn_frames == drawn_frames_ && age_ == 0;
    drawn_frames_ = drawn_frames;
    if (valid_ && !lost && distance <= Margin && cosine >= DirectionCosine && ++age_ < MaximumAge)
        return false;
    camera_ = camera;
    direction_ = direction;
    valid_ = true;
    age_ = 0;
    return true;
}
} // namespace xray::render::r5
