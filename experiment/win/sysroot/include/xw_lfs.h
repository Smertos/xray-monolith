/* force-included for LuaFileSystem's POSIX branch: links and byte locks report ENOSYS */
#include <sys/stat.h>
#include <unistd.h>
#include <errno.h>
#define st_rdev st_dev
#define st_blocks st_size
#define st_blksize st_mode
#define lstat stat
#define F_SETLK 6
#define F_RDLCK 0
#define F_WRLCK 1
#define F_UNLCK 2
struct flock { short l_type, l_whence; off_t l_start, l_len; };
XW_INLINE int xw_nosys(void) { errno = ENOSYS; return -1; }
#define fcntl(...) xw_nosys()
#define symlink(a, b) xw_nosys()
#define link(a, b) xw_nosys()
#define umask(m) ((mode_t)0)
#define S_ISLNK(m) 0
#define S_ISSOCK(m) 0
#define S_ISFIFO(m) 0
#define S_ISBLK(m) 0
#define S_ISCHR(m) (((m) & S_IFMT) == S_IFCHR)
