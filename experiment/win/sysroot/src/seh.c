/* SEH glue: LuaJIT's foreign-exception hook and sigaction() on top of the
 * unhandled-exception filter. */
#include <windows.h>
#include <signal.h>
#include <errno.h>
#include <string.h>
/* LuaJIT calls this when lua_pcall catches a C++ exception. The object is still
 * needed by frames unwound afterwards, so it is leaked, not freed. */
void __DestructExceptionObject(EXCEPTION_RECORD* rec, int nothrow) { (void)rec; (void)nothrow; }
static struct sigaction acts[32];
static LONG filter(PEXCEPTION_POINTERS p) {
  int s; switch (p->ExceptionRecord->ExceptionCode) {
    case 0xC0000005u: case 0xC00000FDu: s = SIGSEGV; break; case 0xC000001Du: case 0xC0000096u: s = SIGILL; break;
    case 0xC0000094u: case 0xC000008Eu: case 0xC0000090u: s = SIGFPE; break; case 0x80000003u: s = SIGTRAP; break; default: return EXCEPTION_CONTINUE_SEARCH; }
  if (acts[s].sa_sigaction) { siginfo_t i = {s, 1, p->ExceptionRecord->ExceptionCode == 0xC0000005u ? (void*)p->ExceptionRecord->ExceptionInformation[1] : p->ExceptionRecord->ExceptionAddress}; struct sigaction a = acts[s]; if (a.sa_flags & SA_RESETHAND) memset(&acts[s], 0, sizeof a); a.sa_sigaction(s, &i, p->ContextRecord); }
  return EXCEPTION_CONTINUE_SEARCH; }
static void crt_signal(int s) { siginfo_t i = {s, 0, 0}; struct sigaction a = acts[s]; if (a.sa_sigaction) a.sa_sigaction(s, &i, 0); }
int sigaction(int s, const struct sigaction* n, struct sigaction* o) {
  if (s <= 0 || s >= 32) { errno = EINVAL; return -1; } if (o) *o = acts[s]; if (!n) return 0; acts[s] = *n;
  if (s == SIGSEGV || s == SIGILL || s == SIGFPE || s == SIGTRAP) SetUnhandledExceptionFilter(filter); else signal(s, crt_signal); return 0; }
