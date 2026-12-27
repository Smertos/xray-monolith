#ifndef XW_PTHREAD_H
#define XW_PTHREAD_H
#include <_xw.h>
#include <sched.h>
typedef unsigned long pthread_t;
typedef unsigned long pthread_key_t;
XW_BEGIN int pthread_key_create(pthread_key_t*, void (*)(void*)); int pthread_key_delete(pthread_key_t); void* pthread_getspecific(pthread_key_t); int pthread_setspecific(pthread_key_t, const void*); pthread_t pthread_self(void); int pthread_setname_np(pthread_t, const char*); XW_END
#endif
