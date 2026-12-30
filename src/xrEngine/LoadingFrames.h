#pragma once

#include <cstdint>

// The frames of a new level that the loading screen hides. First the camera turns
// around once, so that the renderer loads what lies in all directions. Then it looks
// where the player will look, until everything is ready.
namespace xray::loading_frames
{
inline constexpr std::uint32_t Turn = 8;
// CGamePersistent begins to end the loading screen when this many frames are left.
// The automatic brightness needs three frames in the direction of the player.
inline constexpr std::uint32_t Last = 5;

constexpr bool turns(std::uint32_t left, std::uint32_t total)
{
	return total - left < Turn;
}

// How many frames are left after a hidden one.
constexpr std::uint32_t after_frame(std::uint32_t left, std::uint32_t total, bool ready)
{
	const bool settled = ready && !turns(left, total);
	--left;
	return settled && left > Last ? Last : left;
}
}
