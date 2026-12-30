#pragma once

#include <algorithm>
#include <atomic>
#include <chrono>

// Collects the garbage of the scripts on the second thread while the main thread draws.
//
// A cycle visits everything that is alive, so its price does not depend on the garbage it
// finds. After a cycle the collector rests until the scripts have allocated some of that
// size again. Not for long, and then it hurries: one part of a cycle cannot be divided, and
// it takes longer the more script objects have died since the last one. Sizes are in KB.
class CLuaCollector final
{
public:
	using clock = std::chrono::steady_clock;

	// Works until its time for this frame is over, or until the main thread wants the scripts
	// back. Takes at most `most` small steps and returns how many it took.
	int collect(lua_State* L, const std::atomic_bool& drawing, int most)
	{
		const int size = lua_gc(L, LUA_GCCOUNT, 0);
		if (m_collecting && lua_gc(L, LUA_GCPHASE, 0) == LUA_GCPHASE_REST)
			cycle_ended(size); // by the main thread

		const auto end = clock::now() + begin_frame(size);
		int steps = 0;
		while (m_collecting && steps < most)
		{
			const bool main_waits = !drawing.load(std::memory_order_relaxed);
			// One step in each frame, so that a cycle always goes on
			if (steps && (main_waits || clock::now() >= end))
				break;
			// The part that cannot be divided begins when the main thread begins to draw.
			if ((steps || main_waits) && lua_gc(L, LUA_GCPHASE, 0) == LUA_GCPHASE_ATOMIC)
				break;
			++steps;
			if (lua_gc(L, LUA_GCONESTEP, 0))
				cycle_ended(lua_gc(L, LUA_GCCOUNT, 0));
		}

		// The scripts pay for what they allocate only when this thread cannot keep up.
		lua_gc(L, LUA_GCRESTART, behind(lua_gc(L, LUA_GCCOUNT, 0)) ? 0 : -1);
		return steps;
	}

	std::chrono::microseconds begin_frame(int size)
	{
		if (!m_collecting)
		{
			// After loading a level nobody knows how much is alive, so a cycle begins at once.
			if (m_live && size < m_live + allowance())
				return {};
			m_collecting = true;
			m_start = size;
		}
		// The scripts allocate while the cycle runs. When that becomes too much, hurry up.
		const long long late = std::max(size - m_start - allowance(), 0);
		return FrameTime + FrameTime * late / allowance();
	}

	void cycle_ended(int size)
	{
		m_collecting = false;
		m_live = size;
	}

	bool behind(int size) const { return m_collecting && size > m_start + 4 * allowance(); }

private:
	static constexpr std::chrono::microseconds FrameTime{4000};

	int allowance() const { return std::max((m_live ? m_live : m_start) / 20, 2 * 1024); }

	int m_live = 0;
	int m_start = 0;
	bool m_collecting = false;
};
