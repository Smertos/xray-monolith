// windows.h conflicts with the engine's portable platform header, so this file
// does not include stdafx.h.
#include <cstddef>
#include <windows.h>
#include <psapi.h>

size_t committed_process_memory()
{
	PROCESS_MEMORY_COUNTERS counters = {};
	if (!K32GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)))
		return 0;
	return counters.PagefileUsage;
}
