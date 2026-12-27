// A thread can destroy a semaphore as soon as its sem_wait() or sem_trywait()
// returns. Here, the memory is gone then. A sem_post() that still uses it fails.
#include <atomic>
#include <cstdio>
#include <new>
#include <semaphore.h>
#include <thread>
#include <windows.h>

int main()
{
    std::atomic<sem_t*> shared = nullptr;
    constexpr int rounds = 20000;
    std::thread poster([&] {
        for (int round = 0; round < rounds; ++round)
        {
            sem_t* semaphore;
            while (!(semaphore = shared.exchange(nullptr)))
                __builtin_ia32_pause();
            sem_post(semaphore);
        }
    });
    for (int round = 0; round < rounds; ++round)
    {
        void* page = VirtualAlloc(nullptr, sizeof(sem_t), MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
        auto* semaphore = static_cast<sem_t*>(page);
        sem_init(semaphore, 0, 0);
        shared = semaphore;
        while (sem_trywait(semaphore) != 0)
            __builtin_ia32_pause();
        sem_destroy(semaphore);
        VirtualFree(page, 0, MEM_RELEASE);
    }
    poster.join();
    std::puts("passed");
    return 0;
}
