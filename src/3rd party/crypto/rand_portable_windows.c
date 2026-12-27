/* Replaces rand_win.c, which needs the Windows SDK. rand_s() returns numbers
 * from the random generator of Windows. */
#include <openssl/rand.h>
#include <stdlib.h>

int RAND_poll(void)
{
    int i;
    for (i = 0; i < 16; ++i)
    {
        unsigned int value;
        if (rand_s(&value))
            return 0;
        RAND_add(&value, sizeof(value), sizeof(value));
    }
    return 1;
}
