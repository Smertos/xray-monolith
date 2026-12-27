#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

// Acts on its own thread when a frame takes very long, because the game may never
// continue. The destructor waits until the action has ended.
class CFreezeDetector
{
	using clock = std::chrono::steady_clock;

public:
	struct Limits
	{
		std::chrono::milliseconds frame{5000};
		std::chrono::milliseconds loading_step{25000};
		std::chrono::milliseconds check{500};
		std::chrono::milliseconds repeat{5000};
	};

	CFreezeDetector(void (*on_freeze)(), const Limits& limits) :
		on_freeze(on_freeze), limits(limits), thread([this] { run(); })
	{
	}

	~CFreezeDetector()
	{
		{
			std::lock_guard lock(mutex);
			stopped = true;
		}
		wake.notify_one();
		thread.join();
	}

	// The main thread calls this at the start of each frame.
	void frame(bool loads_level)
	{
		loading.store(loads_level, std::memory_order_relaxed);
		last_frame.store(clock::now(), std::memory_order_relaxed);
	}

private:
	void run()
	{
		std::unique_lock lock(mutex);
		std::chrono::milliseconds pause = limits.check;
		while (!wake.wait_for(lock, pause, [this] { return stopped; }))
		{
			const auto limit = loading.load(std::memory_order_relaxed) ? limits.loading_step : limits.frame;
			const bool frozen = clock::now() - last_frame.load(std::memory_order_relaxed) > limit;
			if (frozen)
				on_freeze();
			pause = frozen ? limits.repeat : limits.check;
		}
	}

	void (*const on_freeze)();
	const Limits limits;
	std::atomic<clock::time_point> last_frame = clock::now();
	std::atomic<bool> loading = false;
	std::mutex mutex;
	std::condition_variable wake;
	bool stopped = false;
	std::thread thread; // last, because it uses all others
};
