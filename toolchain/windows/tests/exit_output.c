/* ucrtbase writes buffered output only while its DLL unloads, after Windows has
 * ended the other threads. Real Windows sometimes loses the text then. Here, the
 * process ends after the exit handlers and before the unload, so only the flush
 * of our startup code can save the text, on Wine too. */
#include <stdio.h>
#include <windows.h>

int _crt_atexit(void (*)(void));

static void end_now(void)
{
    TerminateProcess(GetCurrentProcess(), 0);
}

/* A TLS callback runs before the startup code, so this handler runs after all others. */
static void attach(PVOID module, DWORD reason, PVOID reserved)
{
    (void)module;
    (void)reserved;
    if (reason == 1)
        _crt_atexit(end_now);
}
__attribute__((section(".CRT$XLC"), used)) static const PIMAGE_TLS_CALLBACK callback = attach;

int main(void)
{
    printf("text without a line feed or a flush");
    return 0;
}
