// Each argument is one way to die. The handler must run and the exit code must
// name the cause. Wine's own debugger hid two of these faults once.
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <signal.h>
#include <stdexcept>
#include <string_view>
#include <thread>

namespace
{
struct Destructor
{
    ~Destructor() { std::fputs("destructor ran\n", stderr); }
};

[[gnu::noinline]] int overflow(int depth)
{
    volatile char frame[6000];
    frame[depth % sizeof frame] = static_cast<char>(depth);
    if (depth < 0)
        return 0;
    return overflow(depth + 1) + frame[(depth * 7) % sizeof frame];
}

[[gnu::noinline]] void fail()
{
    Destructor local;
    throw std::runtime_error("boom");
}

void fail_in_noexcept() noexcept { fail(); }

void report(int number, siginfo_t* information, void*)
{
    char text[9000]; // The engine's log uses frames of this size.
    std::snprintf(text, sizeof text, "handler signal=%d address=%p\n", number, information->si_addr);
    std::fputs(text, stderr);
    std::fflush(stderr);
}
} // namespace

void report_plain(int number)
{
    std::fprintf(stderr, "signal() handler %d\n", number);
    std::_Exit(8);
}

int main(int count, char** arguments)
{
    const std::string_view mode = count > 1 ? arguments[1] : "";
    if (mode == "signal" || mode == "signal-thread")
    {
        const auto fault = [] {
            std::signal(SIGSEGV, report_plain);
            *reinterpret_cast<volatile int*>(16) = 1;
        };
        mode == "signal" ? fault() : std::thread(fault).join();
    }

    struct sigaction action = {};
    action.sa_sigaction = report;
    action.sa_flags = SA_SIGINFO | SA_RESETHAND;
    for (const int number : {SIGSEGV, SIGILL, SIGFPE, SIGABRT})
        sigaction(number, &action, nullptr);

    if (mode == "access")
        *reinterpret_cast<volatile int*>(16) = 1;
    if (mode == "stack")
        return overflow(1);
    if (mode == "stack-thread")
        std::thread([] { overflow(1); }).join();
    if (mode == "throw")
        fail();
    if (mode == "throw-thread")
        std::thread(fail).join();
    if (mode == "noexcept")
        fail_in_noexcept();
    if (mode == "abort")
        std::abort();
    if (mode == "terminate-handler")
    {
        std::set_terminate([] {
            std::fputs("terminate handler ran\n", stderr);
            std::_Exit(7);
        });
        fail();
    }
    return 0;
}
