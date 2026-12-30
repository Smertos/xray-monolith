#pragma once

#include <cstdint>

namespace xray::main_menu
{
// Escape opens the menu and closes it. A player who sees no menu yet presses it again,
// but still wants to open it. So the menu ignores Escape until the player can have seen it.
class EscapeKey
{
public:
	// Nobody reacts to a picture in less time.
	static constexpr std::uint32_t ReactionMs = 200;

	void menu_opened() { m_drawn = false; }

	void menu_drawn(std::uint32_t frame, std::uint32_t now_ms)
	{
		if (m_drawn)
			return;
		m_drawn = true;
		m_first_frame = frame;
		m_first_ms = now_ms;
	}

	// Keys arrive before the next frame begins. So those that arrive with the number of
	// the first frame were pressed before it was on the screen, however long it took.
	bool closes_menu(std::uint32_t frame, std::uint32_t now_ms) const
	{
		return m_drawn && frame != m_first_frame && now_ms - m_first_ms >= ReactionMs;
	}

private:
	bool m_drawn = false;
	std::uint32_t m_first_frame = 0;
	std::uint32_t m_first_ms = 0;
};
}
