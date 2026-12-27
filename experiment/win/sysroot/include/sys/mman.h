#ifndef XW_SYS_MMAN_H
#define XW_SYS_MMAN_H
#include <sys/types.h>
#define PROT_NONE 0
#define PROT_READ 1
#define PROT_WRITE 2
#define PROT_EXEC 4
#define MAP_SHARED 1
#define MAP_PRIVATE 2
#define MAP_ANONYMOUS 0x20
#define MAP_FAILED ((void*)-1)
XW_BEGIN void* mmap(void*, size_t, int, int, int, off_t); int munmap(void*, size_t); int mprotect(void*, size_t, int); XW_END
#endif
