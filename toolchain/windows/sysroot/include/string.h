#ifndef XW_STRING_H
#define XW_STRING_H
#include <_xw.h>
XW_BEGIN
void* memcpy(void* __restrict, const void* __restrict, size_t);
void* memmove(void*, const void*, size_t);
void* memset(void*, int, size_t);
int memcmp(const void*, const void*, size_t);
void* memchr(const void*, int, size_t);
char* strcpy(char* __restrict, const char* __restrict);
char* strncpy(char* __restrict, const char* __restrict, size_t);
char* strcat(char* __restrict, const char* __restrict);
char* strncat(char* __restrict, const char* __restrict, size_t);
int strcmp(const char*, const char*);
int strncmp(const char*, const char*, size_t);
int strcoll(const char*, const char*);
int _strcoll_l(const char*, const char*, _locale_t);
size_t strxfrm(char* __restrict, const char* __restrict, size_t);
size_t _strxfrm_l(char* __restrict, const char* __restrict, size_t, _locale_t);
char* strchr(const char*, int);
char* strrchr(const char*, int);
char* strstr(const char*, const char*);
char* strpbrk(const char*, const char*);
char* strtok(char* __restrict, const char* __restrict);
char* strtok_s(char* __restrict, const char* __restrict, char** __restrict);
size_t strspn(const char*, const char*);
size_t strcspn(const char*, const char*);
size_t strlen(const char*);
size_t strnlen(const char*, size_t);
char* strerror(int);
errno_t strerror_s(char*, size_t, int);
char* _strdup(const char*);
int _stricmp(const char*, const char*);
int _strnicmp(const char*, const char*, size_t);
char* _strrev(char*);
XW_INLINE char* strdup(const char* s) { return _strdup(s); }
XW_INLINE char* strtok_r(char* __restrict s, const char* __restrict d, char** __restrict p) { return strtok_s(s, d, p); }
XW_INLINE void* memccpy(void* d, const void* s, int c, size_t n) { unsigned char* o = (unsigned char*)d; const unsigned char* i = (const unsigned char*)s; while (n--) if ((*o++ = *i++) == (unsigned char)c) return o; return 0; }
XW_END
#include <strings.h>
#endif
