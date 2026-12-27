#ifndef XW_STDLIB_H
#define XW_STDLIB_H
#include <_xw.h>
#define EXIT_SUCCESS 0
#define EXIT_FAILURE 1
#define RAND_MAX 0x7fff
typedef struct { int quot, rem; } div_t;
typedef struct { long quot, rem; } ldiv_t;
typedef struct { long long quot, rem; } lldiv_t;
XW_BEGIN
int ___mb_cur_max_func(void); int ___mb_cur_max_l_func(_locale_t);
int* __sys_nerr(void);
#define _sys_nerr (*__sys_nerr())
int* __p__fmode(void);
#define _fmode (*__p__fmode())
#define MB_CUR_MAX ((size_t)___mb_cur_max_func())
int* __p___argc(void);
char*** __p___argv(void);
#define __argc (*__p___argc())
#define __argv (*__p___argv())
void* malloc(size_t); void* calloc(size_t, size_t); void* realloc(void*, size_t); void free(void*);
void* _aligned_malloc(size_t, size_t); void* _aligned_realloc(void*, size_t, size_t); void _aligned_free(void*);
size_t _msize(void*);
/* No aligned_alloc: UCRT cannot free() an aligned block, so portable code that
 * pairs the two must fail to compile. Use _aligned_malloc with _aligned_free. */
XW_NORETURN void abort(void); XW_NORETURN void exit(int); XW_NORETURN void _exit(int); XW_NORETURN void _Exit(int); XW_NORETURN void quick_exit(int);
int atexit(void (*)(void)); int at_quick_exit(void (*)(void));
int atoi(const char*); long atol(const char*); long long atoll(const char*); double atof(const char*);
double strtod(const char* __restrict, char** __restrict); float strtof(const char* __restrict, char** __restrict);
long strtol(const char* __restrict, char** __restrict, int); unsigned long strtoul(const char* __restrict, char** __restrict, int);
long long strtoll(const char* __restrict, char** __restrict, int); unsigned long long strtoull(const char* __restrict, char** __restrict, int);
double _strtod_l(const char*, char**, _locale_t); float _strtof_l(const char*, char**, _locale_t);
long long _strtoi64_l(const char*, char**, int, _locale_t); unsigned long long _strtoui64_l(const char*, char**, int, _locale_t);
XW_INLINE long double _strtold_l(const char* s, char** e, _locale_t l) { return _strtod_l(s, e, l); }
XW_INLINE long double strtold(const char* __restrict s, char** __restrict e) { return strtod(s, e); }
int rand(void); void srand(unsigned); errno_t rand_s(unsigned*);
void qsort(void*, size_t, size_t, int (*)(const void*, const void*));
void* bsearch(const void*, const void*, size_t, size_t, int (*)(const void*, const void*));
int abs(int); long labs(long); long long llabs(long long);
div_t div(int, int); ldiv_t ldiv(long, long); lldiv_t lldiv(long long, long long);
int mblen(const char*, size_t); int mbtowc(wchar_t* __restrict, const char* __restrict, size_t); int _mbtowc_l(wchar_t* __restrict, const char* __restrict, size_t, _locale_t);
int wctomb(char*, wchar_t); size_t mbstowcs(wchar_t* __restrict, const char* __restrict, size_t); size_t wcstombs(char* __restrict, const wchar_t* __restrict, size_t);
char* getenv(const char*); wchar_t* _wgetenv(const wchar_t*); int system(const char*); int _putenv_s(const char*, const char*);
char* _fullpath(char*, const char*, size_t);
char* realpath(const char*, char*);
XW_END
#endif
