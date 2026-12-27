/* Startup object: image entry, static init, TLS directory. */
#include <windows.h>
#include <stdlib.h>
#include <stdio.h>
typedef void (*pfn)(void);
#define SEC(n) __attribute__((section(n), used))
/* C++ initialisers live in .ctors for this object format; lld provides the list
 * symbols. .CRT$XI?/XC? is kept for objects that use the MSVC convention. */
extern const pfn __CTOR_LIST__[];
SEC(".CRT$XIA") static const pfn xi_a = 0; SEC(".CRT$XIZ") static const pfn xi_z = 0;
SEC(".CRT$XCA") static const pfn xc_a = 0; SEC(".CRT$XCZ") static const pfn xc_z = 0;
/* keep stack for the exception filter on every thread, also those SDL creates */
static void on_thread(PVOID m, DWORD why, PVOID r) { ULONG n = 0x8000; (void)m; (void)r; if (why == 1 || why == 2) SetThreadStackGuarantee(&n); }
SEC(".CRT$XLB") static const PIMAGE_TLS_CALLBACK xl_b = on_thread;
SEC(".CRT$XLA") static const PIMAGE_TLS_CALLBACK xl_a = 0; SEC(".CRT$XLZ") static const PIMAGE_TLS_CALLBACK xl_z = 0;
SEC(".tls") static char tls_a = 0; SEC(".tls$ZZZ") static char tls_z = 0;
unsigned long _tls_index;
struct tls_dir { const void *start, *end; unsigned long* index; const void* callbacks; unsigned long zero, flags; };
/* lld fills the PE TLS data directory from the symbol _tls_used */
SEC(".rdata$T") const struct tls_dir _tls_used = { &tls_a, &tls_z, &_tls_index, &xl_a + 1, 0, 0 };
const int _fltused = 0x9875;
void* __dso_handle = &__dso_handle;
void __main(void) {} /* clang calls this from main() for this format; init already ran */
int main(int, char**, char**);
int _configure_narrow_argv(int); int _initialize_narrow_environment(void); void _set_app_type(int); int* __p___argc(void); char*** __p___argv(void); char*** __p__environ(void); int _crt_atexit(pfn); int _crt_at_quick_exit(pfn);
int atexit(pfn f) { return _crt_atexit(f); }
int at_quick_exit(pfn f) { return _crt_at_quick_exit(f); }
_Noreturn void xw_assert_fail(const char* e, const char* f, int l) { fprintf(stderr, "assertion failed: %s (%s:%d)\n", e, f, l); fflush(stderr); abort(); }
/* Experiment only: with XW_MODLOG set, append every loaded module at exit. */
int K32EnumProcessModules(HANDLE, HMODULE*, DWORD, DWORD*); DWORD GetModuleFileNameW(HMODULE, LPWSTR, DWORD);
void xw_log_modules(void) {
  static HMODULE m[512]; DWORD n = 0; const char* f = getenv("XW_MODLOG"); FILE* o; if (!f || !(o = fopen(f, "ab"))) return;
  K32EnumProcessModules(GetCurrentProcess(), m, sizeof m, &n);
  for (DWORD i = 0; i < n / sizeof *m && i < 512; ++i) { wchar_t w[600]; char u[1800]; if (GetModuleFileNameW(m[i], w, 600) && WideCharToMultiByte(CP_UTF8, 0, w, -1, u, sizeof u, 0, 0)) fprintf(o, "%s\n", u); }
  fclose(o);
}
static void flush_all(void) { fflush(0); }
static void run(const pfn* a, const pfn* z) { while (++a < z) if (*a) (*a)(); }
void xw_install_filter(void);
static int start(int app) {
  xw_install_filter(); _set_app_type(app); *__p__fmode() = 0x8000; /* binary stdio, as on Linux */
  /* ucrtbase flushes stdio only at DLL unload, after ExitProcess has killed the other threads */
  if (!getenv("XW_NOFLUSH")) _crt_atexit(flush_all);
  if (getenv("XW_MODLOG")) _crt_atexit(xw_log_modules);
  _configure_narrow_argv(1); _initialize_narrow_environment();
  run(&xi_a, &xi_z); run(&xc_a, &xc_z);
  { size_t n = 0; while (__CTOR_LIST__[n + 1]) ++n; for (; n; --n) __CTOR_LIST__[n](); }
  exit(main(*__p___argc(), *__p___argv(), *__p__environ()));
}
int mainCRTStartup(void) { return start(1); }
int WinMainCRTStartup(void) { return start(2); }
