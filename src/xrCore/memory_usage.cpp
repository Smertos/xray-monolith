#include "stdafx.h"
#include <malloc.h>
#include <errno.h>

#if defined(XR_PLATFORM_POSIX)
#include <cstdio>
#include <unistd.h>
#endif

#if defined(XRAY_PORTABLE_WINDOWS)
// memory_usage_portable_windows.cpp
size_t committed_process_memory();
#endif

XRCORE_API void vminfo(size_t* _free, size_t* reserved, size_t* committed)
{
#if defined(XR_PLATFORM_POSIX)
	*_free = *reserved = *committed = 0;

#if defined(XRAY_PORTABLE_WINDOWS)
	*committed = committed_process_memory();
#else
	FILE* statm = std::fopen("/proc/self/statm", "r");
	if (!statm)
		return;

	unsigned long total_pages = 0;
	unsigned long resident_pages = 0;
	const int fields = std::fscanf(statm, "%lu %lu", &total_pages, &resident_pages);
	std::fclose(statm);
	if (fields != 2)
		return;

	const long page_size = sysconf(_SC_PAGESIZE);
	if (page_size <= 0)
		return;

	*committed = static_cast<size_t>(resident_pages) * static_cast<size_t>(page_size);
	*reserved = static_cast<size_t>(total_pages - resident_pages) * static_cast<size_t>(page_size);
#endif
#else
	MEMORY_BASIC_INFORMATION memory_info;
	memory_info.BaseAddress = 0;
	*_free = *reserved = *committed = 0;
	while (VirtualQuery(memory_info.BaseAddress, &memory_info, sizeof(memory_info)))
	{
		switch (memory_info.State)
		{
		case MEM_FREE:
			*_free += memory_info.RegionSize;
			break;
		case MEM_RESERVE:
			*reserved += memory_info.RegionSize;
			break;
		case MEM_COMMIT:
			*committed += memory_info.RegionSize;
			break;
		}
		memory_info.BaseAddress = (char*)memory_info.BaseAddress + memory_info.RegionSize;
	}
#endif
}

XRCORE_API void log_vminfo()
{
	size_t w_free, w_reserved, w_committed;
	vminfo(&w_free, &w_reserved, &w_committed);
#if defined(XR_PLATFORM_POSIX)
	constexpr const char* platform_name = "posix";
#else
	constexpr const char* platform_name = "win32";
#endif
	Msg(
		"* [%s]: free[%llu K], reserved[%llu K], committed[%llu K]",
		platform_name,
		static_cast<unsigned long long>(w_free / 1024),
		static_cast<unsigned long long>(w_reserved / 1024),
		static_cast<unsigned long long>(w_committed / 1024)
	);
}

bool heap_usage(size_t& used, size_t& unused)
{
#if defined(__GLIBC__)
	const struct mallinfo2 info = mallinfo2();
	// The second number counts the large blocks, which have a mapping of their own.
	used = info.uordblks + info.hblkhd;
	unused = info.fordblks;
	return true;
#else
	used = unused = 0;
	return false;
#endif
}

size_t xrMemory::mem_usage()
{
#if defined(XR_PLATFORM_POSIX)
#if defined(__GLIBC__)
	size_t used = 0;
	size_t unused = 0;
	heap_usage(used, unused);
	return used;
#else
	size_t free_bytes = 0;
	size_t reserved_bytes = 0;
	size_t committed_bytes = 0;
	vminfo(&free_bytes, &reserved_bytes, &committed_bytes);
	return committed_bytes;
#endif
#else
	_HEAPINFO hinfo = {};
	int status;
	size_t bytesUsed = 0;
	while ((status = _heapwalk(&hinfo)) == _HEAPOK)
	{
		if (hinfo._useflag == _USEDENTRY)
			bytesUsed += hinfo._size;
	}
	switch (status)
	{
	case _HEAPEMPTY:
		break;
	case _HEAPEND:
		break;
	case _HEAPBADPTR:
		FATAL("bad pointer to heap");
		break;
	case _HEAPBADBEGIN:
		FATAL("bad start of heap");
		break;
	case _HEAPBADNODE:
		FATAL("bad node in heap");
		break;
	}
	return bytesUsed;
#endif
}
