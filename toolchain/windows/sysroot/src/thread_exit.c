/* Destructors of C++ thread_local objects. libc++abi leaves this function to the
 * platform on Windows. The loader calls thread_detach() on the ending thread,
 * before a join of that thread returns. */
#include <stdlib.h>
#include <windows.h>

struct entry
{
    void (*destructor)(void*);
    void* object;
    struct entry* next;
};
static __thread struct entry* entries;

static void run_destructors(void)
{
    /* A destructor can create another thread_local object. */
    while (entries)
    {
        struct entry* entry = entries;
        entries = entry->next;
        entry->destructor(entry->object);
        free(entry);
    }
}

int __cxa_thread_atexit(void (*destructor)(void*), void* object, void* module)
{
    static LONG registered;
    (void)module;
    struct entry* entry = malloc(sizeof *entry);
    if (!entry)
        return -1;
    /* The main thread does not end before exit(). Its objects go first there,
     * because exit() runs the latest registration first. */
    if (!__atomic_exchange_n(&registered, 1, __ATOMIC_RELAXED))
        atexit(run_destructors);
    *entry = (struct entry){destructor, object, entries};
    entries = entry;
    return 0;
}

static void thread_detach(PVOID module, DWORD reason, PVOID reserved)
{
    (void)module;
    (void)reserved;
    if (reason == 3 /* DLL_THREAD_DETACH */)
        run_destructors();
}
__attribute__((section(".CRT$XLD"), used)) static const PIMAGE_TLS_CALLBACK callback = thread_detach;
