/* SEH glue: LuaJIT's foreign-exception hook and sigaction() on top of the
 * unhandled-exception filter. */
#include <windows.h>
#include <signal.h>
#include <errno.h>
#include <execinfo.h>
#include <string.h>
#include <unistd.h>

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

/* After a stack overflow, the handler runs on a thread of its own. */
static volatile DWORD handler_thread;
static CONTEXT* volatile overflow_context;
static volatile int handled;

static DWORD on_other_stack(void* p)
{
    handler_thread = GetCurrentThreadId();
    overflow_context = ((PEXCEPTION_POINTERS)p)->ContextRecord;
    deliver(SIGSEGV, (PEXCEPTION_POINTERS)p);
    handled = 1;
    /* Under Wine, a program can stay alive after this. */
    Sleep(5000);
    TerminateProcess(GetCurrentProcess(), 0xC00000FDu);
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
        for (int wait = 0; t && !handled && wait != 1000; ++wait)
            Sleep(10);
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

/* In a sigaction() handler, this also finds the frames that the fault has
 * interrupted. After a stack overflow, it starts where the stack ended. */
int backtrace(void** frames, int size)
{
    CONTEXT c;
    int n = 0, leaves = 0;
    if (overflow_context && GetCurrentThreadId() == handler_thread)
        c = *overflow_context;
    else
        RtlCaptureContext(&c);
    while (n < size && c.Rip)
    {
        DWORD64 module, frame;
        PVOID data;
        PRUNTIME_FUNCTION f = RtlLookupFunctionEntry(c.Rip, &module, 0);
        frames[n++] = (void*)c.Rip;
        if (f)
            RtlVirtualUnwind(0, module, c.Rip, f, &c, &data, &frame, 0);
        else if (!leaves++)
        { /* a function without a frame, or a call to a wrong address */
            c.Rip = *(DWORD64*)c.Rsp;
            c.Rsp += 8;
        }
        else
            break;
    }
    return n;
}

static char* hex(char* to, DWORD64 value)
{
    for (int shift = 60; shift >= 0; shift -= 4)
        *to++ = "0123456789abcdef"[value >> shift & 15];
    return to;
}

static char* copy(char* to, const char* from)
{
    while (*from)
        *to++ = *from++;
    return to;
}

/* The offset is the one that the PDB and the map file use. */
void backtrace_symbols_fd(void* const* frames, int size, int descriptor)
{
    for (int i = 0; i < size; ++i)
    {
        char line[96], *end = line;
        DWORD64 address = (DWORD64)frames[i], module = 0;
        if (!RtlLookupFunctionEntry(address, &module, 0))
            module = 0;
        end = copy(end, module == (DWORD64)GetModuleHandleW(0) ? "program" : "module at 0x");
        if (module != (DWORD64)GetModuleHandleW(0))
            end = hex(end, module);
        end = hex(copy(end, "(+0x"), address - module);
        end = hex(copy(end, ")[0x"), address);
        end = copy(end, "]\n");
        write(descriptor, line, (size_t)(end - line));
    }
}
