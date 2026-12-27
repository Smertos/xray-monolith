#ifndef XW_SCHED_H
#define XW_SCHED_H
#include <sys/types.h>
typedef struct { unsigned long long bits; } cpu_set_t;
#define CPU_SETSIZE 64
#define CPU_ZERO(s) ((void)((s)->bits = 0))
#define CPU_ISSET(c, s) (((s)->bits >> (c)) & 1)
#define CPU_SET(c, s) ((void)((s)->bits |= 1ull << (c)))
XW_BEGIN int sched_yield(void); int sched_getaffinity(pid_t, size_t, cpu_set_t*); int sched_setaffinity(pid_t, size_t, const cpu_set_t*); XW_END
#endif
