/* xray-win sysroot: written from Microsoft's public API documentation and the
 * C/POSIX standards. Contains no MinGW, Wine, or Microsoft SDK/CRT text. */
#ifndef XW_H
#define XW_H
#include <stddef.h>
#include <stdarg.h>
#ifdef __cplusplus
#define XW_BEGIN extern "C" {
#define XW_END }
#define XW_NORETURN [[noreturn]]
#else
#define XW_BEGIN
#define XW_END
#define XW_NORETURN _Noreturn
#endif
/* C++ gets external linkage, because a module can export only such functions.
 * libc++'s std module exports most of these. C has no inline functions that the
 * linker merges, so there each file keeps its own copy. */
#ifdef __cplusplus
#define XW_INLINE inline
#else
#define XW_INLINE static __inline__ __attribute__((__unused__))
#endif
typedef __WINT_TYPE__ wint_t;
typedef unsigned short wctype_t;
typedef int errno_t;
typedef struct __crt_locale_pointers* _locale_t;
#ifndef XW_NO_SSIZE
typedef long long ssize_t;
#endif
typedef long long off_t;
typedef long long time_t;
typedef long long __time64_t;
#endif
