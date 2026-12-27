// exit() must destroy the thread_local objects of the main thread before every
// static object, also before a static object that is younger.
#include <cstdio>

struct Object
{
    const char* name;
    ~Object() { std::printf("%s ", name); }
};

int main()
{
    thread_local Object first{"thread_local"};
    static Object second{"static"};
    (void)first;
    (void)second;
    return 0;
}
