/* Destructors of C++ thread_local objects. libc++abi leaves this function to the
 * platform on Windows. The list follows the fallback implementation in
 * libcxxabi/src/cxa_thread_atexit.cpp.
 * Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
 * See https://llvm.org/LICENSE.txt for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 *
 * Different here: the loader and the C runtime say when a thread ends. The loader
 * calls thread_detach() before a join of that thread returns. */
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
    (void)module;
    struct entry* entry = malloc(sizeof *entry);
    if (!entry)
        return -1;
    *entry = (struct entry){destructor, object, entries};
    entries = entry;
    return 0;
}

/* exit() calls this before the destructors of static objects. */
static void on_exit(PVOID module, DWORD reason, PVOID reserved)
{
    (void)module;
    (void)reason;
    (void)reserved;
    run_destructors();
}

void _register_thread_local_exe_atexit_callback(PIMAGE_TLS_CALLBACK);

void xw_install_thread_exit(void)
{
    _register_thread_local_exe_atexit_callback(on_exit);
}

static void thread_detach(PVOID module, DWORD reason, PVOID reserved)
{
    (void)module;
    (void)reserved;
    if (reason == 3 /* DLL_THREAD_DETACH */)
        run_destructors();
}
__attribute__((section(".CRT$XLD"), used)) static const PIMAGE_TLS_CALLBACK callback = thread_detach;
