#include <stdlib.h>
#include <alloca.h>
#define _malloca(n) alloca(n)
#define _freea(p) ((void)(p))
#define malloc_usable_size(p) _msize(p)
