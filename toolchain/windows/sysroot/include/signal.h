#ifndef XW_SIGNAL_H
#define XW_SIGNAL_H
#include <_xw.h>
typedef int sig_atomic_t;
#define SIGINT 2
#define SIGILL 4
#define SIGFPE 8
#define SIGSEGV 11
#define SIGTERM 15
#define SIGABRT 22
#define SIGTRAP 5
#define SIG_DFL ((void (*)(int))0)
#define SIG_IGN ((void (*)(int))1)
#define SIG_ERR ((void (*)(int))-1)
#define SIGBUS 10
#define SA_SIGINFO 4
#define SA_RESETHAND 0x80000000
typedef unsigned long long sigset_t;
typedef struct { int si_signo, si_code; void* si_addr; } siginfo_t;
struct sigaction { void (*sa_sigaction)(int, siginfo_t*, void*); sigset_t sa_mask; int sa_flags; };
#define sigemptyset(s) ((void)(*(s) = 0))
XW_BEGIN int sigaction(int, const struct sigaction*, struct sigaction*); void (*signal(int, void (*)(int)))(int); int raise(int); XW_END
#endif
