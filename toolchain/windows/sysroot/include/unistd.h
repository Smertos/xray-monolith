#ifndef XW_UNISTD_H
#define XW_UNISTD_H
#include <sys/types.h>
#include <stdio.h>
#define F_OK 0
#define R_OK 4
#define W_OK 2
#define X_OK 0
#define STDIN_FILENO 0
#define STDOUT_FILENO 1
#define STDERR_FILENO 2
#define _SC_PAGESIZE 1
#define _SC_NPROCESSORS_ONLN 2
XW_BEGIN
int close(int); ssize_t read(int, void*, size_t); ssize_t write(int, const void*, size_t); off_t lseek(int, off_t, int); int access(const char*, int); int unlink(const char*); int rmdir(const char*);
int chdir(const char*); char* getcwd(char*, size_t); pid_t getpid(void); int usleep(useconds_t); long sysconf(int); int isatty(int); int ftruncate(int, off_t); int fsync(int); ssize_t readlink(const char*, char*, size_t);
int dup(int); int dup2(int, int); int pipe(int*); int gethostname(char*, int); uid_t getuid(void); uid_t geteuid(void);
XW_END
#endif
