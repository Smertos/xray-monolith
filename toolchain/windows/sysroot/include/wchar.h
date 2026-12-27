#ifndef XW_WCHAR_H
#define XW_WCHAR_H
#include <_xw.h>
#include <errno.h>
#include <stdio.h>
#include <time.h>
#include <wctype.h>
typedef struct { unsigned long _Wchar; unsigned short _Byte, _State; } mbstate_t;
#ifndef WCHAR_MAX
#define WCHAR_MIN 0
#define WCHAR_MAX 0xffff
#endif
XW_BEGIN
size_t wcslen(const wchar_t*); size_t wcsnlen(const wchar_t*, size_t);
wchar_t* wcscpy(wchar_t* __restrict, const wchar_t* __restrict); wchar_t* wcsncpy(wchar_t* __restrict, const wchar_t* __restrict, size_t);
wchar_t* wcscat(wchar_t* __restrict, const wchar_t* __restrict); wchar_t* wcsncat(wchar_t* __restrict, const wchar_t* __restrict, size_t);
int wcscmp(const wchar_t*, const wchar_t*); int wcsncmp(const wchar_t*, const wchar_t*, size_t);
int _wcsicmp(const wchar_t*, const wchar_t*); int _wcsnicmp(const wchar_t*, const wchar_t*, size_t); wchar_t* _wcsdup(const wchar_t*);
int wcscoll(const wchar_t*, const wchar_t*); int _wcscoll_l(const wchar_t*, const wchar_t*, _locale_t);
size_t wcsxfrm(wchar_t* __restrict, const wchar_t* __restrict, size_t); size_t _wcsxfrm_l(wchar_t* __restrict, const wchar_t* __restrict, size_t, _locale_t);
wchar_t* wcschr(const wchar_t*, wchar_t); wchar_t* wcsrchr(const wchar_t*, wchar_t); wchar_t* wcsstr(const wchar_t*, const wchar_t*); wchar_t* wcspbrk(const wchar_t*, const wchar_t*);
size_t wcsspn(const wchar_t*, const wchar_t*); size_t wcscspn(const wchar_t*, const wchar_t*); wchar_t* wcstok(wchar_t* __restrict, const wchar_t* __restrict, wchar_t** __restrict);
XW_INLINE wchar_t* wmemcpy(wchar_t* __restrict d, const wchar_t* __restrict s, size_t n) { return (wchar_t*)__builtin_memcpy(d, s, n * 2); }
XW_INLINE wchar_t* wmemmove(wchar_t* d, const wchar_t* s, size_t n) { return (wchar_t*)__builtin_memmove(d, s, n * 2); }
XW_INLINE wchar_t* wmemset(wchar_t* d, wchar_t c, size_t n) { size_t i; for (i = 0; i < n; ++i) d[i] = c; return d; }
XW_INLINE wchar_t* wmemchr(const wchar_t* s, wchar_t c, size_t n) { for (; n; --n, ++s) if (*s == c) return (wchar_t*)s; return 0; }
XW_INLINE int wmemcmp(const wchar_t* a, const wchar_t* b, size_t n) { for (; n; --n, ++a, ++b) if (*a != *b) return *a < *b ? -1 : 1; return 0; }
double wcstod(const wchar_t* __restrict, wchar_t** __restrict); float wcstof(const wchar_t* __restrict, wchar_t** __restrict);
XW_INLINE long double wcstold(const wchar_t* __restrict s, wchar_t** __restrict e) { return wcstod(s, e); }
long wcstol(const wchar_t* __restrict, wchar_t** __restrict, int); unsigned long wcstoul(const wchar_t* __restrict, wchar_t** __restrict, int);
long long wcstoll(const wchar_t* __restrict, wchar_t** __restrict, int); unsigned long long wcstoull(const wchar_t* __restrict, wchar_t** __restrict, int);
wint_t btowc(int); int wctob(wint_t);
size_t mbrlen(const char* __restrict, size_t, mbstate_t* __restrict); size_t mbrtowc(wchar_t* __restrict, const char* __restrict, size_t, mbstate_t* __restrict);
size_t wcrtomb(char* __restrict, wchar_t, mbstate_t* __restrict); size_t mbsrtowcs(wchar_t* __restrict, const char** __restrict, size_t, mbstate_t* __restrict);
errno_t wcrtomb_s(size_t*, char*, size_t, wchar_t, mbstate_t*);
size_t wcsrtombs(char* __restrict, const wchar_t** __restrict, size_t, mbstate_t* __restrict);
XW_INLINE int mbsinit(const mbstate_t* p) { return !p || p->_Wchar == 0; }
/* mbsnrtowcs and wcsnrtombs: declared and implemented by libc++ */
wint_t fgetwc(FILE*); wint_t getwc(FILE*); wint_t getwchar(void); wint_t ungetwc(wint_t, FILE*); wchar_t* fgetws(wchar_t* __restrict, int, FILE* __restrict);
wint_t fputwc(wchar_t, FILE*); wint_t putwc(wchar_t, FILE*); wint_t putwchar(wchar_t); int fputws(const wchar_t* __restrict, FILE* __restrict);
int fwide(FILE*, int);
XW_INLINE int vswprintf(wchar_t* __restrict b, size_t n, const wchar_t* __restrict s, va_list a) { return __stdio_common_vswprintf(XW_PRINTF_C99, b, n, s, 0, a); }
XW_INLINE int vfwprintf(FILE* __restrict f, const wchar_t* __restrict s, va_list a) { return __stdio_common_vfwprintf(XW_PRINTF_C99, f, s, 0, a); }
XW_INLINE int vwprintf(const wchar_t* __restrict s, va_list a) { return vfwprintf(stdout, s, a); }
XW_INLINE int vswscanf(const wchar_t* __restrict b, const wchar_t* __restrict s, va_list a) { return __stdio_common_vswscanf(0, b, (size_t)-1, s, 0, a); }
XW_INLINE int swprintf(wchar_t* __restrict b, size_t n, const wchar_t* __restrict s, ...) { XW_VA(vswprintf(b, n, s, a)) }
XW_INLINE int _snwprintf(wchar_t* b, size_t n, const wchar_t* s, ...) { XW_VA(__stdio_common_vswprintf(1, b, n, s, 0, a)) }
XW_INLINE int fwprintf(FILE* __restrict f, const wchar_t* __restrict s, ...) { XW_VA(vfwprintf(f, s, a)) }
XW_INLINE int wprintf(const wchar_t* __restrict s, ...) { XW_VA(vwprintf(s, a)) }
XW_INLINE int swscanf(const wchar_t* __restrict b, const wchar_t* __restrict s, ...) { XW_VA(vswscanf(b, s, a)) }
XW_INLINE int wcscasecmp(const wchar_t* a, const wchar_t* b) { return _wcsicmp(a, b); }
XW_INLINE int wcsncasecmp(const wchar_t* a, const wchar_t* b, size_t n) { return _wcsnicmp(a, b, n); }
XW_INLINE wchar_t* wcsdup(const wchar_t* s) { return _wcsdup(s); }
XW_END
#endif
