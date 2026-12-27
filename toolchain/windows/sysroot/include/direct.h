#ifndef XW_DIRECT_H
#define XW_DIRECT_H
#include <unistd.h>
XW_BEGIN
int _mkdir(const char*);
int _rmdir(const char*);
int _chdir(const char*);
char* _getcwd(char*, int);
wchar_t* _wgetcwd(wchar_t*, int);
XW_END
#endif
