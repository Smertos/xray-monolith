#ifndef XW_SETJMP_H
#define XW_SETJMP_H
#include <_xw.h>
/* Own register-restoring implementation (src/setjmp.S). It does not run SEH
 * unwinding, so it must only cross C frames. */
typedef struct { unsigned long long r[32]; } __attribute__((aligned(16))) jmp_buf[1];
XW_BEGIN
int xw_setjmp(jmp_buf) __attribute__((returns_twice));
XW_NORETURN void xw_longjmp(jmp_buf, int);
XW_END
#define setjmp(b) xw_setjmp(b)
#define _setjmp(b) xw_setjmp(b)
#define longjmp(b, v) xw_longjmp(b, v)
#endif
