#ifndef XW_SYS_TIME_H
#define XW_SYS_TIME_H
#include <time.h>
struct timeval { time_t tv_sec; long tv_usec; };
XW_BEGIN int gettimeofday(struct timeval*, void*); XW_END
#endif
