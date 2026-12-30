#pragma once

#include <algorithm>
#include <atomic>
#include <chrono>

// Collects the garbage of the scripts on the second thread while the main thread draws.
//
// A cycle visits everything that is alive, so its price does not depend on the garbage it
// finds. After a cycle the collector rests until the scripts have allocated a good part of
// that size again. All sizes are in KB.
class CLuaCollector final
{
public:
	using clock = std::chrono::steady_clock;

	// Works until its time for this frame is over, or until the main thread wants the scripts
	// back. Takes at most `most` small steps and returns how many it took.
	int collect(lua_State* L, const std::atomic_bool& drawing, int most)
	{
		const auto end = clock::now() + begin_frame(lua_gc(L, LUA_GCCOUNT, 0));
		int steps = 0;
		while (m_collecting && steps < most && (steps < LeastSteps || (drawing.load(std::memory_order_relaxed) && clock::now() < end)))
		{
			++steps;
			if (lua_gc(L, LUA_GCSTEP, 0) == 1)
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
			if (size < m_live + allowance())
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
	static constexpr std::chrono::microseconds FrameTime{1000};
	// Taken even when the main thread already waits, so that a cycle always goes on.
	static constexpr int LeastSteps = 16;

	int allowance() const { return std::max(m_live / 5, 4 * 1024); }

	int m_live = 0;
	int m_start = 0;
	bool m_collecting = false;
};
