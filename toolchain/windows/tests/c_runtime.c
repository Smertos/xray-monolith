/* The C library, thread-local data, setjmp and the stack probe. */
#include <math.h>
#include <setjmp.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

static __thread int counter = 41;
static jmp_buf target;

int main(int argc, char** argv)
{
    if (argc != 2 || strcmp(argv[1], "argument one"))
        return 1;
    ++counter;
    volatile int before = 0;
    const int jumped = setjmp(target);
    if (!jumped)
    {
        before = 7;
        longjmp(target, 5);
    }
    char text[8];
    const int length = snprintf(text, sizeof text, "%s", "truncated text");
    volatile char large[70000];
    large[sizeof large - 1] = 1;
    volatile double two = 2;
    if (counter != 42 || jumped != 5 || before != 7 || length != 14 || strcmp(text, "truncat") || large[sizeof large - 1] != 1 ||
        fabs(sqrt(two) - 1.41421356) > 1e-6 || !GetCurrentThreadId())
        return 2;
    printf("passed\n");
    return 0;
}
