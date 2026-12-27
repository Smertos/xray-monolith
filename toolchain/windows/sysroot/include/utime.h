#ifndef XW_UTIME_H
#define XW_UTIME_H
#include <_xw.h>
struct utimbuf { time_t actime, modtime; };
XW_BEGIN int utime(const char*, const struct utimbuf*); XW_END
#endif
