#pragma once

#include "R5GeometryOptimization.h"

#include <cstddef>
#include <utility>
#include <vector>

namespace xray::render::r5
{
// The draws of one frame. A draw comes in as a whole and with the use of its
// time, so that it has nothing from the draw that had its place a frame ago.
template <class Draw>
class R5WorldQueue
{
public:
    struct Entry : Draw
    {
        R5GeometryUse use;
    };

    // Limits what is collected while it lives.
    class UseScope
    {
    public:
        UseScope(R5WorldQueue& queue, const R5GeometryUse& limit) noexcept
            : queue_(queue), outer_(queue.use_)
        {
            queue.use_.limit(limit);
        }
        ~UseScope() { queue_.use_ = outer_; }
        UseScope(const UseScope&) = delete;
        UseScope& operator=(const UseScope&) = delete;

    private:
        R5WorldQueue& queue_;
        R5GeometryUse outer_;
    };

    explicit R5WorldQueue(std::size_t capacity)
        : capacity_(capacity)
    {
        draws_.reserve(capacity);
    }

    // Who needs what is being collected now.
    const R5GeometryUse& use() const noexcept { return use_; }
    std::size_t size() const noexcept { return draws_.size(); }
    bool full() const noexcept { return draws_.size() == capacity_; }
    Entry& operator[](std::size_t index) noexcept { return draws_[index]; }
    const Entry& operator[](std::size_t index) const noexcept { return draws_[index]; }
    Entry& back() noexcept { return draws_.back(); }
    auto begin() noexcept { return draws_.begin(); }
    auto end() noexcept { return draws_.end(); }

    bool push(Draw&& draw) noexcept
    {
        if (full())
            return false;
        draws_.push_back({std::move(draw), use_});
        return true;
    }
    void clear() noexcept { draws_.clear(); }

private:
    std::size_t capacity_;
    std::vector<Entry> draws_;
    R5GeometryUse use_;
};
} // namespace xray::render::r5
