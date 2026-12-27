/* The POSIX calls the engine's Linux path uses, on kernel32 + ucrtbase.
 * Paths are UTF-8/ANSI narrow strings; '/' is accepted by Win32 as is. */
#include <windows.h>
#include <errno.h>
#include <io.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <sys/time.h>
#include <unistd.h>
#include <dirent.h>
#include <glob.h>
#include <pthread.h>
#include <sched.h>
#include <utime.h>
#include <fenv.h>
#include <locale.h>
#include <dlfcn.h>
#include <pwd.h>
#include <semaphore.h>
#include <stdio.h>
int _mkdir(const char*);
int _rmdir(const char*);
int _chdir(const char*);
char* _getcwd(char*, int);
const fenv_t xw_fe_dfl_env = {0, 0};
#define EPOCH_DIFF 116444736000000000ll

static UINT cp(void)
{
    return AreFileApisANSI() ? CP_ACP : 1;
}

static int seterr(void)
{
    DWORD e = GetLastError();
    errno = (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND || e == ERROR_INVALID_NAME) ? ENOENT
            : e == ERROR_ACCESS_DENIED || e == ERROR_SHARING_VIOLATION                          ? EACCES
            : e == ERROR_ALREADY_EXISTS || e == ERROR_FILE_EXISTS                               ? EEXIST
            : e == ERROR_NOT_ENOUGH_MEMORY                                                      ? ENOMEM
                                                                                                : EINVAL;
    return -1;
}

static wchar_t* wide(const char* s)
{
    int n = MultiByteToWideChar(cp(), 0, s, -1, 0, 0);
    wchar_t* w = malloc((n + 4) * sizeof *w);
    if (w)
        MultiByteToWideChar(cp(), 0, s, -1, w, n);
    return w;
}

static time_t unix_time(FILETIME f)
{
    return (((long long)f.dwHighDateTime << 32 | f.dwLowDateTime) - EPOCH_DIFF) / 10000000;
}

static FILETIME file_time(time_t t)
{
    long long v = t * 10000000 + EPOCH_DIFF;
    FILETIME f = {(DWORD)v, (DWORD)(v >> 32)};
    return f;
}

static int fill(HANDLE h, struct stat* s)
{
    BY_HANDLE_FILE_INFORMATION i;
    memset(s, 0, sizeof *s);
    if (!GetFileInformationByHandle(h, &i))
    {
        SetLastError(0);
        s->st_mode = S_IFCHR | 0666;
        return 0;
    }
    s->st_mode = (i.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ? S_IFDIR | 0111 : S_IFREG) | 0444 |
                 (i.dwFileAttributes & FILE_ATTRIBUTE_READONLY ? 0 : 0222);
    s->st_dev = i.dwVolumeSerialNumber;
    s->st_ino = (ino_t)i.nFileIndexHigh << 32 | i.nFileIndexLow;
    s->st_nlink = i.nNumberOfLinks;
    s->st_size = (off_t)i.nFileSizeHigh << 32 | i.nFileSizeLow;
    s->st_atime = unix_time(i.ftLastAccessTime);
    s->st_mtime = unix_time(i.ftLastWriteTime);
    s->st_ctime = unix_time(i.ftCreationTime);
    return 0;
}

static HANDLE open_meta(const char* p, DWORD access)
{
    wchar_t* w = wide(p);
    HANDLE h = CreateFileW(w, access, 7, 0, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, 0);
    DWORD e = GetLastError();
    free(w);
    SetLastError(e);
    return h;
}

int stat(const char* p, struct stat* s)
{
    HANDLE h = open_meta(p, FILE_READ_ATTRIBUTES);
    if (h == INVALID_HANDLE_VALUE)
        return seterr();
    fill(h, s);
    CloseHandle(h);
    return 0;
}

int fstat(int d, struct stat* s)
{
    HANDLE h = (HANDLE)_get_osfhandle(d);
    if (h == INVALID_HANDLE_VALUE)
        return -1;
    return fill(h, s);
}

int utime(const char* p, const struct utimbuf* t)
{
    HANDLE h = open_meta(p, FILE_WRITE_ATTRIBUTES);
    FILETIME a, m;
    int ok;
    if (h == INVALID_HANDLE_VALUE)
        return seterr();
    if (t)
    {
        a = file_time(t->actime);
        m = file_time(t->modtime);
    }
    else
    {
        GetSystemTimeAsFileTime(&a);
        m = a;
    }
    ok = SetFileTime(h, 0, &a, &m);
    CloseHandle(h);
    return ok ? 0 : seterr();
}

int mkdir(const char* p, mode_t m)
{
    (void)m;
    return _mkdir(p);
}

int chmod(const char* p, mode_t m)
{
    return _chmod(p, m & 0600);
}

int umask(int m)
{
    return _umask(m);
}

int open(const char* p, int f, ...)
{
    int m = 0600;
    if (f & O_CREAT)
    {
        va_list a;
        va_start(a, f);
        m = va_arg(a, int) & 0600;
        va_end(a);
    }
    return _open(p, f | O_BINARY | O_CLOEXEC, m);
}

int close(int d)
{
    return _close(d);
}

ssize_t read(int d, void* b, size_t n)
{
    return _read(d, b, n > 0x7ffff000 ? 0x7ffff000 : (unsigned)n);
}

ssize_t write(int d, const void* b, size_t n)
{
    return _write(d, b, n > 0x7ffff000 ? 0x7ffff000 : (unsigned)n);
}

off_t lseek(int d, off_t o, int w)
{
    return _lseeki64(d, o, w);
}

int ftruncate(int d, off_t n)
{
    int e = _chsize_s(d, n);
    if (e)
    {
        errno = e;
        return -1;
    }
    return 0;
}

int access(const char* p, int m)
{
    return _access(p, m);
}

int fsync(int d)
{
    return _commit(d);
}

int unlink(const char* p)
{
    return _unlink(p);
}

int rmdir(const char* p)
{
    return _rmdir(p);
}

int chdir(const char* p)
{
    return _chdir(p);
}

char* getcwd(char* b, size_t n)
{
    return _getcwd(b, (int)n);
}

char* realpath(const char* p, char* o)
{
    return _fullpath(o, p, o ? 1024 : 0);
}

pid_t getpid(void)
{
    return (pid_t)GetCurrentProcessId();
}

int isatty(int d)
{
    return _isatty(d);
}

int usleep(useconds_t u)
{
    Sleep((u + 999) / 1000);
    return 0;
}

/* /proc/self/exe is the only link the engine asks for */
ssize_t readlink(const char* p, char* b, size_t n)
{
    if (strcmp(p, "/proc/self/exe"))
    {
        errno = EINVAL;
        return -1;
    }
    DWORD r = GetModuleFileNameA(0, b, (DWORD)n);
    for (DWORD i = 0; i < r; ++i)
        if (b[i] == '\\')
            b[i] = '/';
    return r ? (ssize_t)r : seterr();
}

long sysconf(int n)
{
    SYSTEM_INFO i;
    GetSystemInfo(&i);
    return n == _SC_PAGESIZE ? (long)i.dwAllocationGranularity : (long)i.dwNumberOfProcessors;
}

int sched_yield(void)
{
    SwitchToThread();
    return 0;
}

int sched_getaffinity(pid_t p, size_t n, cpu_set_t* s)
{
    DWORD_PTR a, b;
    (void)p;
    (void)n;
    if (!GetProcessAffinityMask(GetCurrentProcess(), &a, &b))
        return seterr();
    s->bits = a;
    return 0;
}

int sched_setaffinity(pid_t p, size_t n, const cpu_set_t* s)
{
    (void)p;
    (void)n;
    return SetThreadAffinityMask(GetCurrentThread(), s->bits) ? 0 : seterr();
}

pthread_t pthread_self(void)
{
    return GetCurrentThreadId();
}

int pthread_setname_np(pthread_t t, const char* n)
{
    (void)t;
    (void)n;
    return 0;
}

int clock_gettime(clockid_t c, struct timespec* t)
{
    if (c == CLOCK_MONOTONIC)
    {
        LARGE_INTEGER f, v;
        QueryPerformanceFrequency(&f);
        QueryPerformanceCounter(&v);
        t->tv_sec = v.QuadPart / f.QuadPart;
        t->tv_nsec = (long)(v.QuadPart % f.QuadPart * 1000000000 / f.QuadPart);
        return 0;
    }
    FILETIME f;
    GetSystemTimePreciseAsFileTime(&f);
    long long v = ((long long)f.dwHighDateTime << 32 | f.dwLowDateTime) - EPOCH_DIFF;
    t->tv_sec = v / 10000000;
    t->tv_nsec = (long)(v % 10000000 * 100);
    return 0;
}

int nanosleep(const struct timespec* t, struct timespec* r)
{
    (void)r;
    Sleep((DWORD)(t->tv_sec * 1000 + (t->tv_nsec + 999999) / 1000000));
    return 0;
}

int gettimeofday(struct timeval* v, void* z)
{
    struct timespec t;
    (void)z;
    clock_gettime(CLOCK_REALTIME, &t);
    v->tv_sec = t.tv_sec;
    v->tv_usec = t.tv_nsec / 1000;
    return 0;
}

/* anonymous maps use VirtualAlloc, file maps use sections; munmap tries both */
static DWORD prot(int p)
{
    return p & PROT_EXEC    ? (p & PROT_WRITE ? PAGE_EXECUTE_READWRITE : PAGE_EXECUTE_READ)
           : p & PROT_WRITE ? PAGE_READWRITE
           : p & PROT_READ  ? PAGE_READONLY
                            : PAGE_NOACCESS;
}

void* mmap(void* a, size_t n, int p, int f, int d, off_t o)
{
    if (f & MAP_ANONYMOUS)
    {
        void* r = VirtualAlloc(a, n, MEM_RESERVE | MEM_COMMIT, prot(p));
        if (!r)
            seterr();
        return r ? r : MAP_FAILED;
    }
    int priv = f & MAP_PRIVATE, w = p & PROT_WRITE;
    HANDLE m = CreateFileMappingW((HANDLE)_get_osfhandle(d), 0,
                                  w ? (priv ? PAGE_WRITECOPY : PAGE_READWRITE) : PAGE_READONLY, 0, 0, 0);
    if (!m)
    {
        seterr();
        return MAP_FAILED;
    }
    void* r = MapViewOfFile(m, w ? (priv ? FILE_MAP_COPY : FILE_MAP_WRITE | FILE_MAP_READ) : FILE_MAP_READ,
                            (DWORD)((unsigned long long)o >> 32), (DWORD)o, n);
    if (!r)
        seterr();
    CloseHandle(m);
    return r ? r : MAP_FAILED;
}

int munmap(void* a, size_t n)
{
    (void)n;
    return UnmapViewOfFile(a) || VirtualFree(a, 0, MEM_RELEASE) ? 0 : seterr();
}

int mprotect(void* a, size_t n, int p)
{
    DWORD o;
    return VirtualProtect(a, n, prot(p), &o) ? 0 : seterr();
}

struct xw_dir
{
    HANDLE h;
    int first;
    WIN32_FIND_DATAW d;
    struct dirent e;
};

static DIR* find(const char* pat)
{
    wchar_t* w = wide(pat);
    DIR* d = calloc(1, sizeof *d);
    d->h = FindFirstFileW(w, &d->d);
    d->first = 1;
    DWORD e = GetLastError();
    free(w);
    if (d->h == INVALID_HANDLE_VALUE)
    {
        free(d);
        SetLastError(e);
        seterr();
        return 0;
    }
    return d;
}

DIR* opendir(const char* p)
{
    size_t n = strlen(p);
    char* q = malloc(n + 3);
    memcpy(q, p, n);
    strcpy(q + n, n && (p[n - 1] == '/' || p[n - 1] == '\\') ? "*" : "/*");
    DIR* d = find(q);
    free(q);
    return d;
}

struct dirent* readdir(DIR* d)
{
    if (!d->first && !FindNextFileW(d->h, &d->d))
        return 0;
    d->first = 0;
    d->e.d_type = d->d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ? DT_DIR : DT_REG;
    WideCharToMultiByte(cp(), 0, d->d.cFileName, -1, d->e.d_name, sizeof d->e.d_name, 0, 0);
    return &d->e;
}

int closedir(DIR* d)
{
    FindClose(d->h);
    free(d);
    return 0;
}

static int cmp(const void* a, const void* b)
{
    return strcmp(*(char* const*)a, *(char* const*)b);
}

int glob(const char* pat, int flags, int (*err)(const char*, int), glob_t* g)
{
    (void)flags;
    (void)err;
    size_t cap = 0, dir = 0;
    memset(g, 0, sizeof *g);
    for (size_t i = 0; pat[i]; ++i)
        if (pat[i] == '/' || pat[i] == '\\')
            dir = i + 1;
    DIR* d = find(pat);
    if (!d)
        return GLOB_NOMATCH;
    for (struct dirent* e; (e = readdir(d));)
    {
        if (g->gl_pathc + 2 > cap)
        {
            cap = cap ? cap * 2 : 64;
            g->gl_pathv = realloc(g->gl_pathv, cap * sizeof(char*));
        }
        size_t n = strlen(e->d_name);
        char* s = malloc(dir + n + 1);
        memcpy(s, pat, dir);
        memcpy(s + dir, e->d_name, n + 1);
        g->gl_pathv[g->gl_pathc++] = s;
        g->gl_pathv[g->gl_pathc] = 0;
    }
    closedir(d);
    qsort(g->gl_pathv, g->gl_pathc, sizeof(char*), cmp);
    return 0;
}

void globfree(glob_t* g)
{
    for (size_t i = 0; i < g->gl_pathc; ++i)
        free(g->gl_pathv[i]);
    free(g->gl_pathv);
    g->gl_pathv = 0;
    g->gl_pathc = 0;
}

void* dlopen(const char* n, int f)
{
    (void)f;
    if (n && !strncmp(n, "libvulkan", 9))
        n = "vulkan-1.dll";
    return n ? (void*)LoadLibraryA(n) : (void*)GetModuleHandleW(0);
}

void* dlsym(void* h, const char* n)
{
    return (void*)GetProcAddress((HMODULE)h, n);
}

int dlclose(void* h)
{
    return !FreeLibrary((HMODULE)h);
}

char* dlerror(void)
{
    static __thread char b[48];
    DWORD e = GetLastError();
    if (!e)
        return 0;
    SetLastError(0);
    snprintf(b, sizeof b, "Win32 error %lu", e);
    return b;
}

/* Only LC_CTYPE with "" or a UTF-8 name is supported: enough for mbstowcs/wcstombs users. */
locale_t newlocale(int m, const char* n, locale_t b)
{
    (void)m;
    (void)n;
    (void)b;
    return _create_locale(LC_CTYPE, ".UTF-8");
}

void freelocale(locale_t l)
{
    if (l && l != LC_GLOBAL_LOCALE)
        _free_locale(l);
}

locale_t uselocale(locale_t l)
{
    static __thread locale_t cur;
    locale_t old = cur ? cur : LC_GLOBAL_LOCALE;
    if (l)
    {
        _configthreadlocale(_ENABLE_PER_THREAD_LOCALE);
        setlocale(LC_CTYPE, l == LC_GLOBAL_LOCALE ? "C" : ".UTF-8");
        cur = l;
    }
    return old;
}

int gethostname(char* b, int n)
{
    DWORD l = (DWORD)n;
    return GetComputerNameA(b, &l) ? 0 : seterr();
}

uid_t getuid(void)
{
    return 0;
}

uid_t geteuid(void)
{
    return 0;
}

struct passwd* getpwuid(uid_t u)
{
    static struct passwd p;
    (void)u;
    p.pw_name = getenv("USERNAME");
    p.pw_dir = getenv("USERPROFILE");
    return p.pw_name ? &p : 0;
}

int dup(int d)
{
    return _dup(d);
}

int dup2(int a, int b)
{
    return _dup2(a, b);
}

int pipe(int* p)
{
    (void)p;
    errno = ENOSYS;
    return -1;
}

int pthread_key_create(pthread_key_t* k, void (*d)(void*))
{
    *k = FlsAlloc(d);
    return *k == FLS_OUT_OF_INDEXES ? EAGAIN : 0;
}

int pthread_key_delete(pthread_key_t k)
{
    return FlsFree(k) ? 0 : EINVAL;
}

void* pthread_getspecific(pthread_key_t k)
{
    return FlsGetValue(k);
}

int pthread_setspecific(pthread_key_t k, const void* v)
{
    return FlsSetValue(k, (void*)v) ? 0 : EINVAL;
}

int sem_init(sem_t* s, int p, unsigned n)
{
    (void)p;
    s->lock = s->cond = 0;
    s->count = n;
    return 0;
}

int sem_destroy(sem_t* s)
{
    (void)s;
    return 0;
}

int sem_post(sem_t* s)
{
    AcquireSRWLockExclusive((PSRWLOCK)&s->lock);
    ++s->count;
    /* After the unlock, a waiter can return and destroy the semaphore. */
    WakeConditionVariable((PCONDITION_VARIABLE)&s->cond);
    ReleaseSRWLockExclusive((PSRWLOCK)&s->lock);
    return 0;
}

int sem_wait(sem_t* s)
{
    AcquireSRWLockExclusive((PSRWLOCK)&s->lock);
    while (!s->count)
        SleepConditionVariableSRW((PCONDITION_VARIABLE)&s->cond, (PSRWLOCK)&s->lock, INFINITE, 0);
    --s->count;
    ReleaseSRWLockExclusive((PSRWLOCK)&s->lock);
    return 0;
}

int sem_trywait(sem_t* s)
{
    int r = -1;
    AcquireSRWLockExclusive((PSRWLOCK)&s->lock);
    if (s->count)
    {
        --s->count;
        r = 0;
    }
    ReleaseSRWLockExclusive((PSRWLOCK)&s->lock);
    if (r)
        errno = EAGAIN;
    return r;
}
