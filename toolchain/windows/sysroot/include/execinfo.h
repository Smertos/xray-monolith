#ifndef XW_EXECINFO_H
#define XW_EXECINFO_H
#include <_xw.h>
XW_BEGIN
/* Neither function uses the heap, stdio or a lock of the C runtime. */
int backtrace(void**, int); void backtrace_symbols_fd(void* const*, int, int);
XW_END
#endif
