#ifndef XW_IO_H
#define XW_IO_H
#include <_xw.h>
#include <stdint.h>
#include <unistd.h>
XW_BEGIN
int _open(const char*, int, ...); int _wopen(const wchar_t*, int, ...); int _close(int); int _read(int, void*, unsigned); int _write(int, const void*, unsigned);
long long _lseeki64(int, long long, int); int _access(const char*, int); int _isatty(int); int _chsize_s(int, long long); int _dup(int); int _dup2(int, int); int _commit(int);
long long _filelengthi64(int); intptr_t _get_osfhandle(int); int _open_osfhandle(intptr_t, int); int _setmode(int, int); int _unlink(const char*); int _chmod(const char*, int); int _umask(int);
XW_END
#endif
