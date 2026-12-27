/* Link this file into a test program to stop at the first block that is released
 * with the wrong function. UCRT adds a prefix to aligned blocks, so free() of
 * such a block corrupts the heap on Windows. Wine does not notice it. */
#include <stdio.h>
#include <stdlib.h>
#include <windows.h>

#define CAPACITY (1u << 20)
static void* blocks[CAPACITY]; /* open addressing; REMOVED marks a deleted entry */
#define REMOVED ((void*)1)
static SRWLOCK lock;

static void* original(const char* name)
{
    return (void*)GetProcAddress(GetModuleHandleA("ucrtbase.dll"), name);
}

static void stop(const char* message, void* block)
{
    fprintf(stderr, "allocation check: %s %p\n", message, block);
    fflush(stderr);
    TerminateProcess(GetCurrentProcess(), 99);
}

/* Return the slot of block, or the first slot where it can go. */
static void** slot(void* block, int insert)
{
    unsigned index = (unsigned)((uintptr_t)block >> 4) * 2654435761u % CAPACITY;
    for (unsigned count = 0; count < CAPACITY; ++count, index = (index + 1) % CAPACITY)
        if (blocks[index] == block || !blocks[index] || (insert && blocks[index] == REMOVED))
            return &blocks[index];
    stop("too many aligned blocks", block);
    return 0;
}

static void add(void* block)
{
    AcquireSRWLockExclusive(&lock);
    *slot(block, 1) = block;
    ReleaseSRWLockExclusive(&lock);
}

static int contains(void* block, int remove)
{
    AcquireSRWLockExclusive(&lock);
    void** entry = slot(block, 0);
    const int found = *entry == block;
    if (found && remove)
        *entry = REMOVED;
    ReleaseSRWLockExclusive(&lock);
    return found;
}

void free(void* block)
{
    static void (*next)(void*);
    if (!next)
        next = (void (*)(void*))original("free");
    if (block && contains(block, 0))
        stop("free() of an aligned block", block);
    next(block);
}

void* realloc(void* block, size_t size)
{
    static void* (*next)(void*, size_t);
    if (!next)
        next = (void* (*)(void*, size_t))original("realloc");
    if (block && contains(block, 0))
        stop("realloc() of an aligned block", block);
    return next(block, size);
}

void* _aligned_malloc(size_t size, size_t alignment)
{
    static void* (*next)(size_t, size_t);
    if (!next)
        next = (void* (*)(size_t, size_t))original("_aligned_malloc");
    void* block = next(size, alignment);
    if (block)
        add(block);
    return block;
}

void* _aligned_realloc(void* block, size_t size, size_t alignment)
{
    static void* (*next)(void*, size_t, size_t);
    if (!next)
        next = (void* (*)(void*, size_t, size_t))original("_aligned_realloc");
    if (block && !contains(block, 1))
        stop("_aligned_realloc() of an ordinary block", block);
    void* moved = next(block, size, alignment);
    if (moved || size)
        add(moved ? moved : block);
    return moved;
}

void _aligned_free(void* block)
{
    static void (*next)(void*);
    if (!next)
        next = (void (*)(void*))original("_aligned_free");
    if (block && !contains(block, 1))
        stop("_aligned_free() of an ordinary block", block);
    next(block);
}
