#include <io.h>
XW_BEGIN int _locking(int, int, long); XW_END
#define _LK_UNLCK 0
#define _LK_LOCK 1
#define _LK_NBLCK 2
#define LK_UNLCK _LK_UNLCK
#define LK_LOCK _LK_LOCK
#define LK_NBLCK _LK_NBLCK
