#ifndef XW_TIME_H
#define XW_TIME_H
#include <_xw.h>
typedef long clock_t;
struct tm { int tm_sec, tm_min, tm_hour, tm_mday, tm_mon, tm_year, tm_wday, tm_yday, tm_isdst; };
struct timespec { time_t tv_sec; long tv_nsec; };
#define CLOCKS_PER_SEC ((clock_t)1000)
#define TIME_UTC 1
#define CLOCK_REALTIME 0
#define CLOCK_MONOTONIC 1
typedef int clockid_t;
XW_BEGIN
clock_t clock(void);
time_t _time64(time_t*); time_t _mktime64(struct tm*); time_t _mkgmtime64(struct tm*);
double _difftime64(time_t, time_t);
struct tm* _gmtime64(const time_t*); struct tm* _localtime64(const time_t*);
errno_t _gmtime64_s(struct tm*, const time_t*); errno_t _localtime64_s(struct tm*, const time_t*);
char* _ctime64(const time_t*); char* asctime(const struct tm*);
size_t strftime(char* __restrict, size_t, const char* __restrict, const struct tm* __restrict);
size_t _strftime_l(char* __restrict, size_t, const char* __restrict, const struct tm* __restrict, _locale_t);
size_t wcsftime(wchar_t* __restrict, size_t, const wchar_t* __restrict, const struct tm* __restrict);
int _timespec64_get(struct timespec*, int);
void _tzset(void);
int clock_gettime(clockid_t, struct timespec*);
int nanosleep(const struct timespec*, struct timespec*);
XW_INLINE time_t time(time_t* t) { return _time64(t); }
XW_INLINE time_t mktime(struct tm* t) { return _mktime64(t); }
XW_INLINE time_t timegm(struct tm* t) { return _mkgmtime64(t); }
XW_INLINE double difftime(time_t a, time_t b) { return _difftime64(a, b); }
XW_INLINE struct tm* gmtime(const time_t* t) { return _gmtime64(t); }
XW_INLINE struct tm* localtime(const time_t* t) { return _localtime64(t); }
XW_INLINE char* ctime(const time_t* t) { return _ctime64(t); }
XW_INLINE int timespec_get(struct timespec* t, int b) { return _timespec64_get(t, b); }
XW_INLINE struct tm* localtime_r(const time_t* t, struct tm* r) { return _localtime64_s(r, t) ? 0 : r; }
XW_INLINE struct tm* gmtime_r(const time_t* t, struct tm* r) { return _gmtime64_s(r, t) ? 0 : r; }
XW_INLINE void tzset(void) { _tzset(); }
XW_END
#endif
