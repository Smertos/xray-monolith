/* SEH glue: LuaJIT's foreign-exception hook and sigaction() on top of the
 * unhandled-exception filter. */
#include <windows.h>
#include <signal.h>
#include <errno.h>
#include <string.h>

/* LuaJIT calls this when lua_pcall catches a C++ exception. The object is still
 * needed by frames unwound afterwards, so it is leaked, not freed. */
void __DestructExceptionObject(EXCEPTION_RECORD* rec, int nothrow)
{
    (void)rec;
    (void)nothrow;
}
static struct sigaction acts[32];

static void deliver(int s, PEXCEPTION_POINTERS p)
{
    DWORD c = p->ExceptionRecord->ExceptionCode;
    siginfo_t i = {s, 1,
                   c == 0xC0000005u ? (void*)p->ExceptionRecord->ExceptionInformation[1]
                                    : p->ExceptionRecord->ExceptionAddress};
    struct sigaction a = acts[s];
    if (a.sa_flags & SA_RESETHAND)
        memset(&acts[s], 0, sizeof a);
    a.sa_sigaction(s, &i, p->ContextRecord);
}

static DWORD on_other_stack(void* p)
{
    deliver(SIGSEGV, (PEXCEPTION_POINTERS)p);
    return 0;
}

int _seh_filter_exe(unsigned long, PEXCEPTION_POINTERS);

/* The process-wide filter, installed by crt0. */
static LONG filter(PEXCEPTION_POINTERS p)
{
    int s;
    EXCEPTION_RECORD* r = p->ExceptionRecord;
    /* No frame catches this C++ exception. Let RaiseException return, so that
     * __cxa_throw calls std::terminate; Windows would unwind the whole stack. */
    if (r->ExceptionCode == 0x20474343u && !(r->ExceptionFlags & EXCEPTION_NONCONTINUABLE))
        return EXCEPTION_CONTINUE_EXECUTION;
    switch (r->ExceptionCode)
    {
    case 0xC0000005u:
    case 0xC00000FDu:
        s = SIGSEGV;
        break;
    case 0xC000001Du:
    case 0xC0000096u:
        s = SIGILL;
        break;
    case 0xC0000094u:
    case 0xC000008Eu:
    case 0xC0000090u:
        s = SIGFPE;
        break;
    case 0x80000003u:
        s = SIGTRAP;
        break;
    default:
        return EXCEPTION_CONTINUE_SEARCH;
    }
    /* Without a sigaction() handler, UCRT looks for one from signal(). Its own
     * startup code does this in a filter around main(). */
    if (!acts[s].sa_sigaction)
        return _seh_filter_exe(r->ExceptionCode, p);
    if (r->ExceptionCode == 0xC00000FDu)
    { /* almost no stack left here: run the handler on a new thread */
        HANDLE t = CreateThread(0, 0, on_other_stack, p, 0, 0);
        if (t)
        {
            WaitForSingleObject(t, 10000);
            CloseHandle(t);
        }
    }
    else
        deliver(s, p);
    return EXCEPTION_CONTINUE_SEARCH;
}

void xw_install_filter(void)
{
    SetUnhandledExceptionFilter(filter);
}

static void crt_signal(int s)
{
    siginfo_t i = {s, 0, 0};
    struct sigaction a = acts[s];
    if (a.sa_sigaction)
        a.sa_sigaction(s, &i, 0);
}

int sigaction(int s, const struct sigaction* n, struct sigaction* o)
{
    if (s <= 0 || s >= 32)
    {
        errno = EINVAL;
        return -1;
    }
    if (o)
        *o = acts[s];
    if (!n)
        return 0;
    acts[s] = *n;
    if (s == SIGSEGV || s == SIGILL || s == SIGFPE || s == SIGTRAP)
        xw_install_filter();
    else
        signal(s, crt_signal);
    return 0;
}
