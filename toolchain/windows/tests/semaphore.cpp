// A thread can destroy a semaphore as soon as its sem_trywait() returns. Here, it
// puts other data in that memory at once. A sem_post() that still uses the memory
// changes the data. Wine always writes when it wakes a condition variable.
#include <atomic>
#include <cstdio>
#include <cstring>
#include <semaphore.h>
#include <thread>

int main()
{
    constexpr int rounds = 200000;
    alignas(sem_t) unsigned char memory[sizeof(sem_t)];
    std::atomic<int> ready = 0;
    std::atomic<int> posted = 0;
    std::thread poster([&] {
        for (int round = 1; round <= rounds; ++round)
        {
            while (ready != round)
                __builtin_ia32_pause();
            sem_post(reinterpret_cast<sem_t*>(memory));
            posted = round;
        }
    });

    unsigned char other[sizeof memory];
    std::memset(other, 0x55, sizeof other);
    int changed = 0;
    for (int round = 1; round <= rounds; ++round)
    {
        auto* semaphore = reinterpret_cast<sem_t*>(memory);
        sem_init(semaphore, 0, 0);
        ready = round;
        while (sem_trywait(semaphore) != 0)
            __builtin_ia32_pause();
        sem_destroy(semaphore);
        std::memcpy(memory, other, sizeof memory);
        std::atomic_signal_fence(std::memory_order_seq_cst);
        while (posted != round)
            __builtin_ia32_pause();
        changed += std::memcmp(memory, other, sizeof memory) != 0;
    }
    poster.join();
    std::printf("changed=%d\n", changed);
    return changed != 0;
}
