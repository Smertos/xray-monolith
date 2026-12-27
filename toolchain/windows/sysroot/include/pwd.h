#ifndef XW_PWD_H
#define XW_PWD_H
#include <sys/types.h>
struct passwd { char* pw_name; char* pw_dir; };
XW_BEGIN struct passwd* getpwuid(uid_t); uid_t geteuid(void); uid_t getuid(void); XW_END
#endif
