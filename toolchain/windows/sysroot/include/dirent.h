#ifndef XW_DIRENT_H
#define XW_DIRENT_H
#include <sys/types.h>
#define DT_UNKNOWN 0
#define DT_DIR 4
#define DT_REG 8
struct dirent { ino_t d_ino; unsigned char d_type; char d_name[780]; };
typedef struct xw_dir DIR;
XW_BEGIN DIR* opendir(const char*); struct dirent* readdir(DIR*); int closedir(DIR*); XW_END
#endif
