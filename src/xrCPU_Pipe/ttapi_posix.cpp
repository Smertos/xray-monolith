#ifdef XR_MODULES
#include <xmmintrin.h>
#include "xrModules.h"
import std.compat;
import xr.core;
import xr.cpu_pipe;
#endif
#ifndef XR_MODULES
#include "stdafx.h"
#endif
#pragma hdrstop

#include <thread>

namespace
{
struct worker
{
	LPPTTAPI_WORKER_FUNC function{};
	LPVOID parameters{};
};

xr_vector<worker> workers;
DWORD worker_count = 0;
bool initialized = false;
}

extern "C"
{
DWORD ttapi_Init(_processor_info*)
{
	if (initialized)
		return worker_count;

	worker_count = std::thread::hardware_concurrency();
	if (worker_count == 0)
		worker_count = 4;

	if (const char* option = strstr(Core.Params, "-max-threads"))
	{
		unsigned override_count = 0;
		if (sscanf(option + strlen("-max-threads"), "%u", &override_count) == 1
			&& override_count >= 1 && override_count < worker_count)
		{
			worker_count = override_count;
		}
	}

	workers.reserve(worker_count);
	initialized = true;
	return worker_count;
}

VOID ttapi_Done()
{
	workers.clear();
	worker_count = 0;
	initialized = false;
}

DWORD ttapi_GetWorkersCount()
{
	return worker_count;
}

VOID ttapi_AddWorker(LPPTTAPI_WORKER_FUNC function, LPVOID parameters)
{
	workers.push_back({function, parameters});
}

VOID ttapi_RunAllWorkers()
{
	if (workers.empty())
		return;

	std::vector<std::thread, std::allocator<std::thread>> threads;
	threads.reserve(workers.size() - 1);
	for (std::size_t index = 0; index + 1 < workers.size(); ++index)
	{
		const worker task = workers[index];
		threads.emplace_back([task]() { task.function(task.parameters); });
	}

	const worker current_task = workers.back();
	current_task.function(current_task.parameters);
	for (std::thread& thread : threads)
		thread.join();
	workers.clear();
}
}
