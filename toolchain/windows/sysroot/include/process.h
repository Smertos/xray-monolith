#ifndef XW_PROCESS_H
#define XW_PROCESS_H
#include <_xw.h>
#include <stdint.h>
XW_BEGIN
uintptr_t _beginthreadex(void*, unsigned, unsigned (*)(void*), void*, unsigned, unsigned*); void _endthreadex(unsigned);
int _getpid(void);
XW_END
#endif
