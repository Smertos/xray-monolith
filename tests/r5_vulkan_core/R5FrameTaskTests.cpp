#include "R5FrameTask.h"

#include <chrono>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

namespace r5_frame_task_tests
{
using xray::render::r5::R5FrameTask;

void require(bool condition, const std::string& message)
{
    if (!condition)
    {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

// Without locks in the data, so that a thread sanitizer finds a missing order.
void each_frame_is_done_once()
{
    R5FrameTask task("test task");
    task.wait();
    std::vector<int> grass;
    int runs = 0;
    for (int frame = 0; frame != 20000; ++frame)
    {
        grass.clear();
        int input = frame;
        task.start([&] {
            ++runs;
            for (int blade = 0; blade != 8; ++blade)
                grass.push_back(input + blade);
        });
        // Sometimes the worker gets time to begin, and sometimes it does not.
        if (frame % 3 == 0)
            std::this_thread::yield();
        task.wait();
        input = -1;
        require(runs == frame + 1 && grass.size() == 8U && grass.back() == frame + 7,
            "frame " + std::to_string(frame) + " has the wrong work");
        task.wait();
    }
}

void the_work_can_run_beside_the_caller()
{
    using namespace std::chrono_literals;
    R5FrameTask task("test task");
    std::atomic<bool> began = false;
    std::thread::id worker;
    task.start([&] {
        worker = std::this_thread::get_id();
        began = true;
        began.notify_all();
        std::this_thread::sleep_for(5ms);
    });
    began.wait(false);
    task.wait();
    require(worker != std::this_thread::get_id(), "the caller did the work of a free worker");
}

// The caller often does the work itself, before the worker is awake. The worker must
// still take the next work, although the state is then the same as before.
void a_late_worker_takes_the_next_work()
{
    using namespace std::chrono_literals;
    R5FrameTask task("test task");
    for (int round = 0; round != 2000; ++round)
    {
        for (int frame = 0; frame != round % 7; ++frame)
        {
            task.start([] {});
            task.wait();
        }
        std::atomic<bool> began = false;
        task.start([&] { began = true; });
        const auto start = std::chrono::steady_clock::now();
        while (!began)
        {
            require(std::chrono::steady_clock::now() - start < 10s,
                "the worker sleeps although work is ready, in round " + std::to_string(round));
            std::this_thread::yield();
        }
        task.wait();
    }
}

void unfinished_work_ends_before_the_task()
{
    int done = 0;
    for (int index = 0; index != 200; ++index)
    {
        R5FrameTask task("test task");
        task.start([&] { ++done; });
    }
    require(done == 200, "work was lost with its task");
}
} // namespace r5_frame_task_tests

int R5FrameTaskTests(int, char**)
{
    using namespace r5_frame_task_tests;
    each_frame_is_done_once();
    the_work_can_run_beside_the_caller();
    a_late_worker_takes_the_next_work();
    unfinished_work_ends_before_the_task();
    return EXIT_SUCCESS;
}
