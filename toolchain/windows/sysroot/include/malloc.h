#include <stdlib.h>
#include <alloca.h>
#define _malloca(n) alloca(n)
#define _freea(p) ((void)(p))
#define malloc_usable_size(p) _msize(p)
#include <mm_malloc.h> /* Clang's _mm_malloc uses _aligned_malloc */
