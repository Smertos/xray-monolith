#pragma once

#ifndef XR_MODULES
#include "R5DrawPacket.h"
#endif

#include <algorithm>
#include <cstdint>

namespace xray::render::r5
{
struct UiExtent
{
    std::uint32_t width = 0;
    std::uint32_t height = 0;
};

class UiState
{
public:
    void set_extent(UiExtent value) noexcept
    {
        extent = value;
        update_effective_scissor();
    }

    void set_scissor(bool enabled, UiScissor value = {}) noexcept
    {
        scissor_enabled = enabled;
        requested_scissor_ = value;
        update_effective_scissor();
    }

    const UiScissor& effective_scissor() const noexcept { return scissor; }

    UiExtent extent;
    bool scissor_enabled = false;

private:
    void update_effective_scissor() noexcept
    {
        if (!scissor_enabled)
        {
            scissor = { 0, 0, extent.width, extent.height };
            return;
        }

        const std::int64_t left = std::max<std::int64_t>(0, requested_scissor_.x);
        const std::int64_t top = std::max<std::int64_t>(0, requested_scissor_.y);
        const std::int64_t right = std::min<std::int64_t>(extent.width,
            static_cast<std::int64_t>(requested_scissor_.x) + requested_scissor_.width);
        const std::int64_t bottom = std::min<std::int64_t>(extent.height,
            static_cast<std::int64_t>(requested_scissor_.y) + requested_scissor_.height);
        scissor.x = static_cast<std::int32_t>(left);
        scissor.y = static_cast<std::int32_t>(top);
        scissor.width = right > left ? static_cast<std::uint32_t>(right - left) : 0;
        scissor.height = bottom > top ? static_cast<std::uint32_t>(bottom - top) : 0;
    }

    UiScissor scissor;
    UiScissor requested_scissor_;
};
} // namespace xray::render::r5
