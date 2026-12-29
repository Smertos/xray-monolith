// Connects to the profiler of this process as tracy-capture does. It checks what
// the player's computer must not notice: open ports, changed crash handlers, and
// data that is collected while nobody records.
#include "../../src/xrCore/profiler.h"
#include "../../src/xrProfiler/Profiler.h"

#include "common/TracyProtocol.hpp"

#include <arpa/inet.h>
#include <csignal>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

namespace profiler_tests
{
using namespace std::chrono_literals;
namespace profiler = xray::profiler;

void require(bool condition, const char* message)
{
    if (condition)
        return;
    std::fprintf(stderr, "FAIL: %s\n", message);
    std::fflush(stderr);
    std::_Exit(EXIT_FAILURE);
}

int connect_to_profiler(std::uint16_t port)
{
    sockaddr_in address = {};
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    for (int attempt = 0; attempt != 500; ++attempt)
    {
        const int connection = socket(AF_INET, SOCK_STREAM, 0);
        if (connect(connection, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == 0)
            return connection;
        close(connection);
        std::this_thread::sleep_for(10ms);
    }
    return -1;
}

// The profiler sends something all the time, so only a time limit ends this.
std::size_t receive_for(int connection, std::chrono::milliseconds duration)
{
    const auto end = profiler::Clock::now() + duration;
    std::array<char, 65536> buffer;
    std::size_t received = 0;
    pollfd wait = {connection, POLLIN, 0};
    while (profiler::Clock::now() < end)
    {
        if (poll(&wait, 1, 10) <= 0)
            continue;
        const ssize_t size = recv(connection, buffer.data(), buffer.size(), 0);
        if (size <= 0)
            break;
        received += static_cast<std::size_t>(size);
    }
    return received;
}

void start_recording(int connection)
{
    const std::uint32_t version = tracy::ProtocolVersion;
    require(send(connection, tracy::HandshakeShibboleth, tracy::HandshakeShibbolethSize, 0) ==
            static_cast<ssize_t>(tracy::HandshakeShibbolethSize) &&
            send(connection, &version, sizeof(version), 0) == sizeof(version),
        "the handshake was not sent");
}

bool active_within(bool expected, std::chrono::milliseconds limit)
{
    const auto end = profiler::Clock::now() + limit;
    while (profiler::Clock::now() < end)
    {
        profiler::begin_frame();
        if (profiler::active() == expected)
            return true;
        std::this_thread::sleep_for(5ms);
    }
    return false;
}

// Each listening socket of the process in /proc/net/tcp has an inode, but the port
// is enough: the test chooses one that nothing else uses.
bool only_listens_locally(std::uint16_t port)
{
    char suffix[8];
    std::snprintf(suffix, sizeof(suffix), ":%04X", port);
    bool found = false;
    for (const char* path : {"/proc/net/tcp", "/proc/net/tcp6"})
    {
        std::ifstream file(path);
        std::string line;
        while (std::getline(file, line))
        {
            std::vector<std::string> fields;
            for (std::size_t at = 0; (at = line.find_first_not_of(' ', at)) != std::string::npos;)
            {
                const std::size_t end = line.find(' ', at);
                fields.push_back(line.substr(at, end - at));
                at = end;
            }
            if (fields.size() < 4 || fields[3] != "0A" || !fields[1].ends_with(suffix))
                continue;
            const std::string address = fields[1].substr(0, fields[1].size() - 5);
            if (address != "0100007F" && address != "00000000000000000000000001000000")
                return false;
            found = true;
        }
    }
    return found;
}

void own_handler(int) {}

void use_all_kinds()
{
    PROF_EVENT();
    PROF_EVENT("Named zone");
    PROF_PARTS(part, "First part");
    PROF_NEXT(part, "Second part");
    const auto now = profiler::Clock::now();
    profiler::add_zone("Ended zone", now - 1ms, now);
    profiler::plot("Number", 7);
    profiler::plot_bytes("Process memory", 1 << 20);
    profiler::message(profiler::Severity::Error, "! message");
    profiler::set_gpu_clock(5'000'000, now);
    profiler::add_gpu_zone("node", 3'000'000, 4'000'000);
}
} // namespace profiler_tests

int ProfilerTests(int, char**)
{
    using namespace profiler_tests;

    constexpr std::array signals = {SIGSEGV, SIGABRT, SIGILL, SIGFPE, SIGBUS, SIGPIPE, SIGPWR};
    for (const int number : signals)
        std::signal(number, own_handler);

    const auto port = static_cast<std::uint16_t>(20000 + getpid() % 10000);
    setenv("TRACY_PORT", std::to_string(port).c_str(), 1);

    // All of this must also work before the profiler has started.
    profiler::begin_frame();
    use_all_kinds();
    const auto before = profiler::Clock::now();
    profiler::start();
    profiler::start();
    require(profiler::Clock::now() - before < 100ms, "starting the profiler delays the game");

    int connection = connect_to_profiler(port);
    require(connection >= 0, "the profiler does not listen");
    require(only_listens_locally(port), "the profiler listens to other computers");
    for (const int number : signals)
    {
        require(std::signal(number, own_handler) == own_handler,
            "the profiler replaced a signal handler");
    }

    // A connection without the handshake is no recording.
    require(!active_within(true, 100ms), "zones are collected although nobody records");
    start_recording(connection);
    require(active_within(true, 5000ms), "a recording does not turn on the zones");
    receive_for(connection, 300ms);
    const std::size_t idle = receive_for(connection, 200ms);
    for (int frame = 0; frame != 100; ++frame)
    {
        profiler::begin_frame();
        use_all_kinds();
    }
    require(receive_for(connection, 200ms) > idle + 1000, "the recording gets no zones");

    // The next recording must work too. A zone of the last one ends without effect.
    {
        PROF_EVENT("Spans two recordings");
        close(connection);
        require(active_within(false, 5000ms), "zones are collected after the recording ended");
        use_all_kinds();
        connection = connect_to_profiler(port);
        start_recording(connection);
        require(active_within(true, 5000ms), "the second recording does not turn on the zones");
    }
    receive_for(connection, 300ms);
    for (int frame = 0; frame != 100; ++frame)
        use_all_kinds();
    require(receive_for(connection, 200ms) > idle + 1000, "the second recording gets no zones");
    close(connection);
    return EXIT_SUCCESS;
}
