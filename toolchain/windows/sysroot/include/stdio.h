#ifndef XW_STDIO_H
#define XW_STDIO_H
#include <_xw.h>
typedef struct _iobuf { void* _opaque; } FILE;
typedef long long fpos_t;
#define EOF (-1)
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2
#define BUFSIZ 512
#define FILENAME_MAX 260
#define FOPEN_MAX 20
#define L_tmpnam 260
#define TMP_MAX 2147483647
#define _IOFBF 0x0000
#define _IOLBF 0x0040
#define _IONBF 0x0004
/* option bits of the documented-by-use UCRT entry points */
#define XW_PRINTF_C99 0x0002ull
#define _CRT_INTERNAL_LOCAL_PRINTF_OPTIONS 0ull
#define _CRT_INTERNAL_PRINTF_STANDARD_SNPRINTF_BEHAVIOR XW_PRINTF_C99
XW_BEGIN
FILE* __acrt_iob_func(unsigned);
#define stdin (__acrt_iob_func(0))
#define stdout (__acrt_iob_func(1))
#define stderr (__acrt_iob_func(2))
int __stdio_common_vfprintf(unsigned long long, FILE*, const char*, _locale_t, va_list);
int __stdio_common_vsprintf(unsigned long long, char*, size_t, const char*, _locale_t, va_list);
int __stdio_common_vfwprintf(unsigned long long, FILE*, const wchar_t*, _locale_t, va_list);
int __stdio_common_vswprintf(unsigned long long, wchar_t*, size_t, const wchar_t*, _locale_t, va_list);
int __stdio_common_vfscanf(unsigned long long, FILE*, const char*, _locale_t, va_list);
int __stdio_common_vsscanf(unsigned long long, const char*, size_t, const char*, _locale_t, va_list);
int __stdio_common_vswscanf(unsigned long long, const wchar_t*, size_t, const wchar_t*, _locale_t, va_list);
FILE* fopen(const char* __restrict, const char* __restrict); FILE* freopen(const char* __restrict, const char* __restrict, FILE* __restrict);
FILE* _wfopen(const wchar_t*, const wchar_t*); FILE* _fdopen(int, const char*); int _fileno(FILE*);
FILE* _fsopen(const char*, const char*, int); FILE* _popen(const char*, const char*); int _pclose(FILE*);
int fclose(FILE*); int fflush(FILE*); int feof(FILE*); int ferror(FILE*); void clearerr(FILE*);
size_t fread(void* __restrict, size_t, size_t, FILE* __restrict); size_t fwrite(const void* __restrict, size_t, size_t, FILE* __restrict);
int fgetc(FILE*); int getc(FILE*); int getchar(void); int ungetc(int, FILE*); char* fgets(char* __restrict, int, FILE* __restrict);
int fputc(int, FILE*); int putc(int, FILE*); int putchar(int); int fputs(const char* __restrict, FILE* __restrict); int puts(const char*);
int fseek(FILE*, long, int); long ftell(FILE*); void rewind(FILE*); int fgetpos(FILE* __restrict, fpos_t* __restrict); int fsetpos(FILE*, const fpos_t*);
int _fseeki64(FILE*, long long, int); long long _ftelli64(FILE*);
int setvbuf(FILE* __restrict, char* __restrict, int, size_t); void setbuf(FILE* __restrict, char* __restrict);
int remove(const char*); int rename(const char*, const char*); FILE* tmpfile(void); char* tmpnam(char*); void perror(const char*);
void _lock_file(FILE*); void _unlock_file(FILE*);
int _get_stream_buffer_pointers(FILE*, char***, char***, int**);
XW_INLINE int vfprintf(FILE* __restrict f, const char* __restrict s, va_list a) { return __stdio_common_vfprintf(XW_PRINTF_C99, f, s, 0, a); }
XW_INLINE int vprintf(const char* __restrict s, va_list a) { return vfprintf(stdout, s, a); }
XW_INLINE int vsnprintf(char* __restrict b, size_t n, const char* __restrict s, va_list a) { int r = __stdio_common_vsprintf(XW_PRINTF_C99, b, n, s, 0, a); return r < 0 ? -1 : r; }
XW_INLINE int vsprintf(char* __restrict b, const char* __restrict s, va_list a) { return vsnprintf(b, (size_t)-1 >> 1, s, a); }
XW_INLINE int vfscanf(FILE* __restrict f, const char* __restrict s, va_list a) { return __stdio_common_vfscanf(0, f, s, 0, a); }
XW_INLINE int vscanf(const char* __restrict s, va_list a) { return vfscanf(stdin, s, a); }
XW_INLINE int vsscanf(const char* __restrict b, const char* __restrict s, va_list a) { return __stdio_common_vsscanf(0, b, (size_t)-1, s, 0, a); }
#define XW_VA(call) va_list a; int r; va_start(a, s); r = call; va_end(a); return r;
__attribute__((format(printf, 2, 3))) XW_INLINE int fprintf(FILE* __restrict f, const char* __restrict s, ...) { XW_VA(vfprintf(f, s, a)) }
__attribute__((format(printf, 1, 2))) XW_INLINE int printf(const char* __restrict s, ...) { XW_VA(vprintf(s, a)) }
__attribute__((format(printf, 3, 4))) XW_INLINE int snprintf(char* __restrict b, size_t n, const char* __restrict s, ...) { XW_VA(vsnprintf(b, n, s, a)) }
__attribute__((format(printf, 2, 3))) XW_INLINE int sprintf(char* __restrict b, const char* __restrict s, ...) { XW_VA(vsprintf(b, s, a)) }
XW_INLINE int fscanf(FILE* __restrict f, const char* __restrict s, ...) { XW_VA(vfscanf(f, s, a)) }
XW_INLINE int scanf(const char* __restrict s, ...) { XW_VA(vscanf(s, a)) }
XW_INLINE int sscanf(const char* __restrict b, const char* __restrict s, ...) { XW_VA(vsscanf(b, s, a)) }
XW_INLINE int _sscanf_l(const char* b, const char* s, _locale_t l, ...) { va_list a; int r; va_start(a, l); r = __stdio_common_vsscanf(0, b, (size_t)-1, s, l, a); va_end(a); return r; }
XW_INLINE FILE* fdopen(int d, const char* m) { return _fdopen(d, m); }
XW_INLINE int fileno(FILE* f) { return _fileno(f); }
XW_INLINE int fseeko(FILE* f, off_t o, int w) { return _fseeki64(f, o, w); }
XW_INLINE off_t ftello(FILE* f) { return _ftelli64(f); }
XW_INLINE FILE* popen(const char* c, const char* m) { return _popen(c, m); }
XW_INLINE int pclose(FILE* f) { return _pclose(f); }
XW_END
#endif
