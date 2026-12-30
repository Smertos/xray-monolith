#ifndef xrPoolH
#define xrPoolH

//#pragma once

// The pool keeps the memory of a destroyed object, so AddressSanitizer needs to be told.
#if defined(__SANITIZE_ADDRESS__)
#	define XR_POOL_POISON
#elif defined(__has_feature)
#	if __has_feature(address_sanitizer)
#		define XR_POOL_POISON
#	endif
#endif
#ifdef XR_POOL_POISON
#	include <sanitizer/asan_interface.h>
#endif

template <class T, int granularity>
class poolSS
{
private:
	T* list;
	xr_vector<T*> blocks;
private:
	T** access(T* P) { return (T**)LPVOID(P); }

	static void forbid(T* P)
	{
#ifdef XR_POOL_POISON
		__asan_poison_memory_region(P, sizeof(T));
#endif
	}

	static void allow(T* P)
	{
#ifdef XR_POOL_POISON
		__asan_unpoison_memory_region(P, sizeof(T));
#endif
	}

	void block_create()
	{
		// Allocate
		VERIFY(0 == list);
		list = xr_alloc<T>(granularity);
		blocks.push_back(list);

		// Partition
		for (int it = 0; it < (granularity - 1); it++)
		{
			T* E = list + it;
			*access(E) = E + 1;
		}
		*access(list + granularity - 1) = NULL;
		for (int it = 0; it < granularity; it++)
			forbid(list + it);
	}

public:
	poolSS()
	{
		list = 0;
	}

	~poolSS()
	{
		for (u32 b = 0; b < blocks.size(); b++)
			xr_free(blocks[b]);
	}

	T* create()
	{
		if (0 == list) block_create();

		T* E = list;
		allow(E);
		list = *access(list);
		return new(E)T();
	}

	void destroy(T*& P)
	{
		P->~T();
		*access(P) = list;
		list = P;
		forbid(P);
		P = NULL;
	}

	void clear()
	{
		list = 0;
		for (u32 b = 0; b < blocks.size(); b++)
			xr_free(blocks[b]);
		blocks.clear();
	}
};
#endif
