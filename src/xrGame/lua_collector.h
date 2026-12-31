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
		const auto phase = [L] { return lua_gc(L, LUA_GCPHASE, 0); };
		const int size = lua_gc(L, LUA_GCCOUNT, 0);
		// The main thread and scripts can end a cycle too. In a cycle the value is not known yet.
		if (!m_live || phase() == LUA_GCPHASE_REST)
			m_live = lua_gc(L, LUA_GCLIVE, 0);

		const auto end = clock::now() + time(size, m_live);
		int steps = 0;
		while (steps < most && (phase() != LUA_GCPHASE_REST || (!steps && !rests(size, m_live))))
		{
			const bool main_waits = !drawing.load(std::memory_order_relaxed);
			// One step in each frame, so that a cycle always goes on
			if (steps && (main_waits || clock::now() >= end))
				break;
			// The part that cannot be divided begins when the main thread begins to draw.
			if ((steps || main_waits) && phase() == LUA_GCPHASE_ATOMIC)
				break;
			++steps;
			lua_gc(L, LUA_GCONESTEP, 0);
		}

		// The cycle has ended here, so what is alive can be much more than before.
		if (phase() == LUA_GCPHASE_REST)
			m_live = lua_gc(L, LUA_GCLIVE, 0);

		// The scripts pay for what they allocate only when this thread cannot keep up.
		lua_gc(L, LUA_GCRESTART, behind(lua_gc(L, LUA_GCCOUNT, 0), m_live) ? 0 : -1);
		return steps;
	}

	// `live` is what the last cycle has left alive, without what was allocated during that
	// cycle. Else the memory can grow a little with each cycle, and all limits with it.
	static bool rests(int size, int live) { return size < live + allowance(live); }

	// The more garbage there is, the more time it gets.
	static std::chrono::microseconds time(int size, int live)
	{
		return std::chrono::microseconds(4000ll * std::max(size - live, allowance(live)) / allowance(live));
	}

	static bool behind(int size, int live) { return size > live + 4 * allowance(live); }

private:
	static int allowance(int live) { return std::max(live / 10, 4 * 1024); }

	int m_live = 0;
};
