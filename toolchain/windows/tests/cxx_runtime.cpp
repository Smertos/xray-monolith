// C++26, exceptions, RTTI, thread-local data, threads, files and text formatting.
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <exception>
#include <filesystem>
#include <flat_map>
#include <format>
#include <fstream>
#include <iostream>
#include <locale>
#include <memory>
#include <mutex>
#include <print>
#include <random>
#include <regex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <typeinfo>
#include <vector>

static_assert(__cplusplus > 202302L);
static_assert(sizeof(long double) == 8 && sizeof(wchar_t) == 2 && sizeof(long) == 4 && sizeof(void*) == 8);

namespace
{
namespace fs = std::filesystem;
using namespace std::chrono_literals;

int failures = 0;

void check(bool passed, const char* text)
{
    if (!passed)
    {
        ++failures;
        std::println("FAILED: {}", text);
    }
}
#define CHECK(condition) check((condition), #condition)

std::string initialization_order;
struct Recorder
{
    explicit Recorder(char name) { initialization_order += name; }
};
const Recorder first('a'), second('b');

std::atomic<int> thread_locals_destroyed = 0;
struct ThreadLocal
{
    int value = 5;
    ~ThreadLocal() { ++thread_locals_destroyed; }
};
thread_local ThreadLocal thread_local_value;

struct Base
{
    virtual ~Base() = default;
};
struct Left : virtual Base
{
    int left = 1;
};
struct Right : virtual Base
{
    int right = 2;
};
struct Both : Left, Right
{
};

struct CountOnExit
{
    int& count;
    ~CountOnExit() { ++count; }
};

[[gnu::noinline]] void throw_from_depth(int depth, int& unwound)
{
    CountOnExit guard{unwound};
    volatile char frame[5000]; // Larger than a page, so the stack probe takes part.
    frame[depth] = 1;
    if (depth == 0)
        throw std::out_of_range("deep");
    throw_from_depth(depth - 1, unwound);
    frame[0] = frame[depth];
}

void exceptions()
{
    int unwound = 0;
    try
    {
        throw_from_depth(20, unwound);
    }
    catch (const std::logic_error& error)
    {
        CHECK(std::string(error.what()) == "deep");
    }
    CHECK(unwound == 21);

    int nested = 0;
    try
    {
        try
        {
            throw 7;
        }
        catch (...)
        {
            std::throw_with_nested(std::runtime_error("outer"));
        }
    }
    catch (const std::exception& error)
    {
        try
        {
            std::rethrow_if_nested(error);
        }
        catch (int value)
        {
            nested = value;
        }
    }
    CHECK(nested == 7);

    std::exception_ptr transported;
    std::thread([&] {
        try
        {
            throw std::bad_alloc();
        }
        catch (...)
        {
            transported = std::current_exception();
        }
    }).join();
    bool caught = false;
    try
    {
        std::rethrow_exception(transported);
    }
    catch (const std::bad_alloc&)
    {
        caught = true;
    }
    CHECK(caught);
}

void type_information()
{
    const std::unique_ptr<Base> object = std::make_unique<Both>();
    const Base& base = *object;
    CHECK(dynamic_cast<const Right&>(base).right == 2);
    CHECK(dynamic_cast<const Left*>(&base) != nullptr);
    CHECK(typeid(base) == typeid(Both));
}

void threads()
{
    constexpr int Count = 8;
    std::mutex mutex;
    std::condition_variable finished;
    int done = 0;
    std::atomic<int> caught = 0;
    std::vector<std::jthread> workers;
    for (int index = 0; index != Count; ++index)
    {
        workers.emplace_back([&] {
            ++thread_local_value.value;
            static const Recorder once('m');
            try
            {
                int unwound = 0;
                throw_from_depth(5, unwound);
            }
            catch (const std::exception&)
            {
                ++caught;
            }
            const std::lock_guard lock(mutex);
            ++done;
            finished.notify_all();
        });
    }
    {
        std::unique_lock lock(mutex);
        CHECK(finished.wait_for(lock, 10s, [&] { return done == Count; }));
    }
    workers.clear();
    CHECK(caught == Count);
    CHECK(thread_locals_destroyed == Count);
    CHECK(thread_local_value.value == 5);
    CHECK(initialization_order == "abm");

    std::unique_lock lock(mutex);
    const auto start = std::chrono::steady_clock::now();
    CHECK(!finished.wait_for(lock, 50ms, [] { return false; }));
    CHECK(std::chrono::steady_clock::now() - start >= 45ms);
}

void files()
{
    const fs::path folder = fs::temp_directory_path() / u8"xray-\u00e9-\u0436";
    fs::remove_all(folder);
    CHECK(fs::create_directories(folder / "sub"));
    std::ofstream(folder / "sub/a.txt", std::ios::binary) << "line\n" << 3.25 << '\n';
    CHECK(fs::file_size(folder / "sub/a.txt") == 10);
    std::ifstream input(folder / "sub/a.txt");
    std::string word;
    double number = 0;
    input >> word >> number;
    input.close();
    CHECK(word == "line" && number == 3.25);
    CHECK(std::distance(fs::recursive_directory_iterator(folder), fs::recursive_directory_iterator()) == 2);

    std::error_code error;
    fs::rename(folder / "sub/a.txt", folder / "b.txt", error);
    CHECK(!error && fs::exists(folder / "b.txt"));
    static_cast<void>(fs::file_size(folder / "missing", error));
    CHECK(error == std::errc::no_such_file_or_directory);
    CHECK(fs::remove_all(folder) == 3);
}

void text()
{
    std::ostringstream stream;
    stream << std::hex << 255 << ' ' << std::boolalpha << true;
    CHECK(stream.str() == "ff true");
    std::flat_map<int, std::string> map{{2, "two"}, {1, "one"}};
    CHECK(std::format("{} {:.3f}", map.begin()->second, 1.0 / 3) == "one 0.333");
    CHECK(std::stod("1e3") == 1000.0 && std::to_string(42) == "42");
    CHECK(std::regex_match("r5_core", std::regex("r[0-9]_\\w+")));
    CHECK(std::locale::classic().name() == "C");
    std::random_device random;
    CHECK(random() != random() || random() != random());
}
} // namespace

int main()
{
    CHECK(initialization_order == "ab");
    exceptions();
    type_information();
    threads();
    files();
    text();
    std::cout << "failures=" << failures << '\n';
    return failures;
}
