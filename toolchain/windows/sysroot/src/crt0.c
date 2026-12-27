/* Startup object: image entry, static init, TLS directory. */
#include <windows.h>
#include <stdlib.h>
#include <stdio.h>
typedef void (*pfn)(void);
#define SEC(n) __attribute__((section(n), used))
/* C++ initialisers live in .ctors for this object format; lld provides the list
 * symbols. */
extern const pfn __CTOR_LIST__[];

/* keep stack for the exception filter on every thread, also those SDL creates */
static void on_thread(PVOID m, DWORD why, PVOID r)
{
    ULONG n = 0x8000;
    (void)m;
    (void)r;
    if (why == 1 || why == 2)
        SetThreadStackGuarantee(&n);
}

SEC(".CRT$XLB") static const PIMAGE_TLS_CALLBACK xl_b = on_thread;
SEC(".CRT$XLA") static const PIMAGE_TLS_CALLBACK xl_a = 0;
SEC(".CRT$XLZ") static const PIMAGE_TLS_CALLBACK xl_z = 0;
SEC(".tls") static char tls_a = 0;
SEC(".tls$ZZZ") static char tls_z = 0;
unsigned long _tls_index;

struct tls_dir
{
    const void *start, *end;
    unsigned long* index;
    const void* callbacks;
    unsigned long zero, flags;
};
/* lld fills the PE TLS data directory from the symbol _tls_used */
SEC(".rdata$T") const struct tls_dir _tls_used = {&tls_a, &tls_z, &_tls_index, &xl_a + 1, 0, 0};
const int _fltused = 0x9875;
void* __dso_handle = &__dso_handle;

void __main(void) {} /* clang calls this from main() for this format; init already ran */

int main(int, char**, char**);
int _configure_narrow_argv(int);
int _initialize_narrow_environment(void);
void _set_app_type(int);
int* __p___argc(void);
char*** __p___argv(void);
char*** __p__environ(void);
int _crt_atexit(pfn);
int _crt_at_quick_exit(pfn);

int atexit(pfn f)
{
    return _crt_atexit(f);
}

int at_quick_exit(pfn f)
{
    return _crt_at_quick_exit(f);
}

_Noreturn void xw_assert_fail(const char* e, const char* f, int l)
{
    fprintf(stderr, "assertion failed: %s (%s:%d)\n", e, f, l);
    fflush(stderr);
    abort();
}

static void flush_all(void)
{
    fflush(0);
}

void xw_install_filter(void);

_Noreturn void mainCRTStartup(void)
{
    size_t count = 0;
    xw_install_filter();
    _set_app_type(1);
    *__p__fmode() = 0x8000; /* binary stdio, as on Linux */
    /* ucrtbase flushes stdio only at DLL unload, after ExitProcess has killed the other threads */
    _crt_atexit(flush_all);
    _configure_narrow_argv(1);
    _initialize_narrow_environment();
    while (__CTOR_LIST__[count + 1])
        ++count;
    for (; count; --count)
        __CTOR_LIST__[count]();
    exit(main(*__p___argc(), *__p___argv(), *__p__environ()));
}
