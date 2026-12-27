#include <openssl/rand.h>
#include <stdlib.h>
int RAND_poll(void) { unsigned v; int i; for (i = 0; i < 16; ++i) { if (rand_s(&v)) return 0; RAND_add(&v, sizeof v, sizeof v); } return 1; }
