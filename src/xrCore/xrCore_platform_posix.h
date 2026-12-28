#pragma once

// POSIX compatibility at the legacy engine boundary. New platform-facing code
// should use the engine platform runtime instead of adding more Win32-shaped
// calls here.

#include "printf_format.h"

#include <algorithm>
#include <alloca.h>
#include <cerrno>
#include <cctype>
#include <climits>
#include <cstdarg>
#include <cmath>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <cwchar>
#include <dirent.h>
#include <fcntl.h>
#include <glob.h>
#include <locale.h>
#include <pthread.h>
#include <sched.h>
#include <string>
#include <strings.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <mutex>
#include <unordered_map>
#include <unistd.h>
#include <utime.h>
#include <vector>

#define XR_PLATFORM_LINUX 1
#define XR_PLATFORM_POSIX 1
#if defined(__x86_64__)
#define XR_ARCHITECTURE_X64 1
#endif

#define _LINUX 1
#define WINAPI
#define CALLBACK
#define APIENTRY
#define __cdecl
#define _cdecl
#define __stdcall
#define _stdcall
#define __fastcall
#define interface struct
#define __declspec(...)
#define __forceinline inline __attribute__((always_inline))
#define __pragma(...)
#define __except(condition) catch (...)
#define __int64 long long
#define _alloca alloca

#ifndef MAX_PATH
#define MAX_PATH (PATH_MAX + 1)
#endif
#ifndef _MAX_PATH
#define _MAX_PATH MAX_PATH
#endif

using BOOL = std::int32_t;
using BYTE = std::uint8_t;
using WORD = std::uint16_t;
using DWORD = std::uint32_t;
using LPBYTE = BYTE*;
using LPWORD = WORD*;
using LPDWORD = DWORD*;
using LONG = std::int32_t;
using ULONG = unsigned long;
using UINT = unsigned int;
using UINT32 = std::uint32_t;
using INT = int;
using INT64 = std::int64_t;
using UINT64 = std::uint64_t;
using INT_PTR = std::intptr_t;
using UINT_PTR = std::uintptr_t;
using LONG_PTR = std::intptr_t;
using ULONG_PTR = std::uintptr_t;
using DWORD_PTR = std::uintptr_t;
using SIZE_T = std::size_t;
using HRESULT = std::int32_t;
using errno_t = int;
using LRESULT = long;
using WPARAM = UINT_PTR;
using LPARAM = LONG_PTR;

using HANDLE = void*;
using HMODULE = void*;
using HINSTANCE = void*;
using HWND = void*;
using HDC = void*;
using HMONITOR = void*;
using PVOID = void*;
using LPVOID = void*;
using LPCVOID = const void*;
using LPSTR = char*;
using PSTR = char*;
using LPTSTR = char*;
using LPCSTR = const char*;
using LPCTSTR = const char*;
using WCHAR = wchar_t;
using LPWSTR = wchar_t*;
using LPCWSTR = const wchar_t*;

struct EXCEPTION_POINTERS
{
};
using PEXCEPTION_POINTERS = EXCEPTION_POINTERS*;

struct RECT
{
    long left;
    long top;
    long right;
    long bottom;
};
using PRECT = RECT*;

struct POINT
{
    long x;
    long y;
};
using PPOINT = POINT*;
using LPPOINT = POINT*;

struct SYSTEMTIME
{
    WORD wYear{};
    WORD wMonth{};
    WORD wDayOfWeek{};
    WORD wDay{};
    WORD wHour{};
    WORD wMinute{};
    WORD wSecond{};
    WORD wMilliseconds{};
};

inline void GetLocalTime(SYSTEMTIME* result)
{
    if (!result)
        return;
    timespec now{};
    clock_gettime(CLOCK_REALTIME, &now);
    std::tm local{};
    localtime_r(&now.tv_sec, &local);
    result->wYear = static_cast<WORD>(local.tm_year + 1900);
    result->wMonth = static_cast<WORD>(local.tm_mon + 1);
    result->wDayOfWeek = static_cast<WORD>(local.tm_wday);
    result->wDay = static_cast<WORD>(local.tm_mday);
    result->wHour = static_cast<WORD>(local.tm_hour);
    result->wMinute = static_cast<WORD>(local.tm_min);
    result->wSecond = static_cast<WORD>(local.tm_sec);
    result->wMilliseconds = static_cast<WORD>(now.tv_nsec / 1000000);
}

struct WAVEFORMATEX
{
    WORD wFormatTag{};
    WORD nChannels{};
    DWORD nSamplesPerSec{};
    DWORD nAvgBytesPerSec{};
    WORD nBlockAlign{};
    WORD wBitsPerSample{};
    WORD cbSize{};
};

#define WAVE_FORMAT_PCM 1

using CRITICAL_SECTION = std::recursive_mutex;

inline void InitializeCriticalSection(CRITICAL_SECTION*) {}
inline void DeleteCriticalSection(CRITICAL_SECTION*) {}
inline void EnterCriticalSection(CRITICAL_SECTION* section) { section->lock(); }
inline void LeaveCriticalSection(CRITICAL_SECTION* section) { section->unlock(); }
inline BOOL TryEnterCriticalSection(CRITICAL_SECTION* section) { return section->try_lock(); }

struct SYSTEM_INFO
{
    DWORD dwAllocationGranularity{};
};

inline void GetSystemInfo(SYSTEM_INFO* info)
{
    if (info)
        info->dwAllocationGranularity = static_cast<DWORD>(sysconf(_SC_PAGESIZE));
}

#ifndef TRUE
#define TRUE 1
#endif
#ifndef FALSE
#define FALSE 0
#endif
#define CONST const

#define _O_WRONLY O_WRONLY
#define _O_RDONLY O_RDONLY
#define _O_TRUNC O_TRUNC
#define _O_CREAT O_CREAT
#define _O_BINARY 0
#define _S_IWRITE S_IWRITE
#define _S_IREAD S_IREAD
#define O_BINARY 0
#define O_SEQUENTIAL 0
#define SH_DENYWR 0
#define _SH_DENYNO 0

#define GENERIC_READ 0x80000000u
#define GENERIC_WRITE 0x40000000u
#define FILE_SHARE_READ 0x00000001u
#define FILE_SHARE_WRITE 0x00000002u
#define OPEN_EXISTING 3u
#define CREATE_ALWAYS 2u
#define PAGE_READONLY 0x02u
#define PAGE_READWRITE 0x04u
#define FILE_MAP_READ 0x0004u
#define FILE_MAP_ALL_ACCESS 0x001fu
#define FILE_ATTRIBUTE_READONLY 0x00000001u
#define FILE_ATTRIBUTE_HIDDEN 0x00000002u
#define FILE_ATTRIBUTE_NORMAL 0x00000080u
#define INVALID_FILE_ATTRIBUTES 0xffffffffu
#define INVALID_HANDLE_VALUE reinterpret_cast<HANDLE>(static_cast<std::intptr_t>(-1))
#define FILE_BEGIN SEEK_SET
#define FILE_CURRENT SEEK_CUR
#define FILE_END SEEK_END
#define INVALID_SET_FILE_POINTER 0xffffffffu
#define MB_ICONERROR 0x00000010u
#define MB_OK 0u
#define INFINITE 0xffffffffu
#define WAIT_OBJECT_0 0u
#define WAIT_ABANDONED 0x00000080u
#define WAIT_TIMEOUT 0x00000102u
#define WAIT_FAILED 0xffffffffu
#define DLL_PROCESS_DETACH 0u
#define DLL_PROCESS_ATTACH 1u
#define E_NOTIMPL static_cast<HRESULT>(0x80004001u)
#define DPNSEND_NOCOMPLETE 0x0001u
#define DPNSEND_NONSEQUENTIAL 0x0002u
#define DPNSEND_PRIORITY_HIGH 0x0004u
#define DPNSEND_GUARANTEED 0x0008u

#define _stricmp strcasecmp
#define strcmpi strcasecmp
#define stricmp strcasecmp
#define _strnicmp strncasecmp
#define strnicmp strncasecmp
#define lstrcpy strcpy
#define _vsnprintf vsnprintf
#define _snprintf snprintf
#define _chdir chdir
#define _getcwd getcwd
#define _access access
#define _open open
#define _close close
#define _fdopen fdopen
#define _write write
#define _read read
#define _utime utime
#define _utimbuf utimbuf
#define _finite isfinite
#define _copysign copysign
#define _wtoi(value) wcstol((value), nullptr, 10)
#define _wtoi64(value) wcstoll((value), nullptr, 10)
#define _wcsicmp wcscasecmp
#define wcsicmp wcscasecmp
#define _strtoui64 strtoull
#define _atoi64 atoll
#define _strlwr strlwr
#define _tzset tzset
#define _MAX_DRIVE 3
#define _MAX_DIR 256
#define _MAX_FNAME 256
#define _MAX_EXT 256
#define _A_HIDDEN 0x02
#define _A_SUBDIR 0x10

#define ZeroMemory(pointer, size) std::memset((pointer), 0, (size))
#define CopyMemory(destination, source, size) std::memcpy((destination), (source), (size))
#define SUCCEEDED(result) ((result) >= 0)
#define FAILED(result) ((result) < 0)
#define S_OK 0L
#define S_FALSE 1L
#define E_FAIL static_cast<HRESULT>(0x80004005L)
#define RGB(red, green, blue) \
    (static_cast<DWORD>(static_cast<BYTE>(red)) | \
        (static_cast<DWORD>(static_cast<BYTE>(green)) << 8) | \
        (static_cast<DWORD>(static_cast<BYTE>(blue)) << 16))

#undef min
#undef max
#define __min(left, right) std::min((left), (right))
#define __max(left, right) std::max((left), (right))

inline char* itoa(int value, char* buffer, int radix)
{
    if (!buffer || radix < 2 || radix > 36)
        return nullptr;

    static constexpr char digits[] = "0123456789abcdefghijklmnopqrstuvwxyz";
    const bool negative = value < 0 && radix == 10;
    unsigned int remaining = negative
        ? 0u - static_cast<unsigned int>(value)
        : static_cast<unsigned int>(value);
    char reversed[sizeof(unsigned int) * CHAR_BIT + 1];
    std::size_t count = 0;
    do
    {
        reversed[count++] = digits[remaining % static_cast<unsigned int>(radix)];
        remaining /= static_cast<unsigned int>(radix);
    } while (remaining != 0);

    char* output = buffer;
    if (negative)
        *output++ = '-';
    while (count != 0)
        *output++ = reversed[--count];
    *output = '\0';
    return buffer;
}

inline char* _strdate(char* buffer)
{
    if (!buffer)
        return nullptr;
    const std::time_t now = std::time(nullptr);
    std::tm local{};
    localtime_r(&now, &local);
    std::strftime(buffer, 9, "%m/%d/%y", &local);
    return buffer;
}

inline std::tm* _localtime64(const std::time_t* value)
{
    if (!value)
        return nullptr;
    thread_local std::tm result{};
    return localtime_r(value, &result);
}

inline char* _strtime(char* buffer)
{
    if (!buffer)
        return nullptr;
    const std::time_t now = std::time(nullptr);
    std::tm local{};
    localtime_r(&now, &local);
    std::strftime(buffer, 9, "%H:%M:%S", &local);
    return buffer;
}

inline void Sleep(unsigned milliseconds)
{
    usleep(static_cast<useconds_t>(milliseconds) * 1000);
}

inline DWORD GetCurrentProcessId()
{
    return static_cast<DWORD>(getpid());
}

inline DWORD GetCurrentThreadId()
{
    const pthread_t thread = pthread_self();
    std::uintptr_t value = 0;
    static_assert(sizeof(thread) <= sizeof(value));
    std::memcpy(&value, &thread, sizeof(thread));
    return static_cast<DWORD>(value);
}

inline DWORD GetLastError()
{
    return static_cast<DWORD>(errno);
}

inline void OutputDebugStringA(const char* text)
{
    std::fputs(text ? text : "", stderr);
}

inline void OutputDebugString(const char* text)
{
    OutputDebugStringA(text);
}

inline BOOL SwitchToThread()
{
    return sched_yield() == 0;
}

inline void convert_path_separators(char* path);

// The engine separates path components with '\\'. POSIX treats that as an
// ordinary file name character, so every system call needs a converted copy.
class native_path
{
public:
    explicit native_path(const char* path) : m_path(path ? path : "") { convert_path_separators(m_path.data()); }
    operator const char*() const { return m_path.c_str(); }

private:
    std::string m_path;
};

XR_PRINTF_FORMAT(1, 2) void __cdecl Msg(LPCSTR format, ...);

// The sharing flags and the permissions of the Windows functions mean something
// else here: a new file gets the usual permissions, which the umask of the user
// reduces.
inline int open_file(const char* path, int flags)
{
    const int descriptor = open(path, flags, 0666);
#if !defined(_WIN32)
    if (descriptor < 0 && errno == EACCES)
    {
        // Earlier builds created files that nobody may read or write.
        struct stat info{};
        if (stat(path, &info) == 0 && S_ISREG(info.st_mode) && (info.st_mode & 0777) == 0 &&
            info.st_uid == geteuid() && chmod(path, 0644) == 0)
        {
            Msg("! Repaired the permissions of the file: %s", path);
            return open(path, flags, 0666);
        }
        errno = EACCES;
    }
#endif
    return descriptor;
}

inline int _sopen(const char* path, int flags, int, int = 0) { return open_file(path, flags); }

inline int _mkdir(const char* path)
{
    return mkdir(native_path(path), S_IRWXU);
}

inline int _filelength(int descriptor)
{
    struct stat info{};
    return fstat(descriptor, &info) == 0 ? static_cast<int>(info.st_size) : -1;
}

inline char* strupr(char* text)
{
    if (!text)
        return nullptr;
    for (char* cursor = text; *cursor; ++cursor)
        *cursor = static_cast<char>(std::toupper(static_cast<unsigned char>(*cursor)));
    return text;
}

#define _strupr strupr

inline char* strlwr(char* text)
{
    if (!text)
        return nullptr;
    for (char* cursor = text; *cursor; ++cursor)
        *cursor = static_cast<char>(std::tolower(static_cast<unsigned char>(*cursor)));
    return text;
}

inline int strcat_s(char* destination, std::size_t size, const char* source)
{
    if (!destination || !source)
        return EINVAL;
    const std::size_t used = std::strlen(destination);
    if (used >= size || std::strlen(source) >= size - used)
        return ERANGE;
    std::strcat(destination, source);
    return 0;
}

inline int vsprintf_s(char* destination, std::size_t size, const char* format, va_list args)
{
    return std::vsnprintf(destination, size, format, args);
}

template <std::size_t Size>
inline int vsprintf_s(char (&destination)[Size], const char* format, va_list args)
{
    return std::vsnprintf(destination, Size, format, args);
}

inline void convert_path_separators(char* path)
{
    if (!path)
        return;
    for (char* cursor = path; *cursor; ++cursor)
    {
        if (*cursor == '\\')
            *cursor = '/';
    }
}

inline int xr_unlink(const char* path)
{
    if (!path)
        return -1;
    char* converted = strdup(path);
    convert_path_separators(converted);
    const int result = unlink(converted);
    free(converted);
    return result;
}

inline std::tm* localtime_safe(const std::time_t* value, std::tm* result)
{
    return localtime_r(value, result);
}

inline void _splitpath(const char* path, char* drive, char* directory, char* filename, char* extension)
{
    if (!path)
        return;
    if (drive)
        drive[0] = '\0';

    const char* leaf = path;
    for (const char* cursor = path; *cursor; ++cursor)
    {
        if (*cursor == '/' || *cursor == '\\')
            leaf = cursor + 1;
    }

    if (directory)
    {
        const std::size_t size = static_cast<std::size_t>(leaf - path);
        std::memcpy(directory, path, size);
        directory[size] = '\0';
    }

    const char* dot = std::strrchr(leaf, '.');
    const char* end = dot ? dot : leaf + std::strlen(leaf);
    if (filename)
    {
        const std::size_t size = static_cast<std::size_t>(end - leaf);
        std::memcpy(filename, leaf, size);
        filename[size] = '\0';
    }
    if (extension)
        std::strcpy(extension, dot ? dot : "");
}

inline errno_t _splitpath_s(
    const char* path,
    char* drive, std::size_t drive_size,
    char* directory, std::size_t directory_size,
    char* filename, std::size_t filename_size,
    char* extension, std::size_t extension_size)
{
    char path_drive[_MAX_DRIVE] = {};
    char path_directory[MAX_PATH] = {};
    char path_filename[_MAX_FNAME] = {};
    char path_extension[_MAX_EXT] = {};
    _splitpath(path, path_drive, path_directory, path_filename, path_extension);

    const auto copy_part = [](char* output, std::size_t output_size, const char* value)
    {
        if (!output)
            return true;
        if (output_size == 0 || std::strlen(value) >= output_size)
            return false;
        std::strcpy(output, value);
        return true;
    };

    return copy_part(drive, drive_size, path_drive)
        && copy_part(directory, directory_size, path_directory)
        && copy_part(filename, filename_size, path_filename)
        && copy_part(extension, extension_size, path_extension)
        ? 0 : ERANGE;
}

inline errno_t _ui64toa_s(std::uint64_t value, char* buffer, std::size_t buffer_size, int radix)
{
    if (!buffer || buffer_size == 0 || radix < 2 || radix > 36)
        return EINVAL;
    static constexpr char digits[] = "0123456789abcdefghijklmnopqrstuvwxyz";
    char reversed[65];
    std::size_t count = 0;
    do
    {
        reversed[count++] = digits[value % static_cast<unsigned>(radix)];
        value /= static_cast<unsigned>(radix);
    } while (value != 0);
    if (count >= buffer_size)
        return ERANGE;
    for (std::size_t index = 0; index < count; ++index)
        buffer[index] = reversed[count - index - 1];
    buffer[count] = '\0';
    return 0;
}

inline errno_t _i64toa_s(std::int64_t value, char* buffer, std::size_t buffer_size, int radix)
{
    if (value >= 0 || radix != 10)
        return _ui64toa_s(static_cast<std::uint64_t>(value), buffer, buffer_size, radix);
    if (!buffer || buffer_size < 2)
        return ERANGE;
    buffer[0] = '-';
    return _ui64toa_s(0u - static_cast<std::uint64_t>(value), buffer + 1, buffer_size - 1, radix);
}

template <std::size_t Size>
inline int strcpy_s(char (&destination)[Size], const char* source)
{
    if (!source || std::strlen(source) >= Size)
    {
        destination[0] = '\0';
        return ERANGE;
    }
    std::strcpy(destination, source);
    return 0;
}

inline int strcpy_s(char* destination, std::size_t size, const char* source)
{
    if (!destination || !source || std::strlen(source) >= size)
    {
        if (destination && size)
            destination[0] = '\0';
        return ERANGE;
    }
    std::strcpy(destination, source);
    return 0;
}

template <std::size_t Size>
inline int strncpy_s(char (&destination)[Size], const char* source, std::size_t count)
{
    if (!source || count >= Size)
    {
        destination[0] = '\0';
        return ERANGE;
    }
    std::strncpy(destination, source, count);
    destination[count] = '\0';
    return 0;
}

inline int strncpy_s(char* destination, std::size_t size, const char* source, std::size_t count)
{
    if (!destination || !source || size == 0)
        return EINVAL;
    const std::size_t copied = std::min(count, size - 1);
    std::strncpy(destination, source, copied);
    destination[copied] = '\0';
    return std::strlen(source) > copied ? ERANGE : 0;
}

inline int vsnprintf_s(char* destination, std::size_t size, std::size_t, const char* format, va_list args)
{
    return std::vsnprintf(destination, size, format, args);
}

using xrpid_t = pid_t;

namespace xray_posix_detail
{
enum class HandleKind
{
    File,
    Mapping,
    Event,
};

struct HandleBase
{
    explicit HandleBase(HandleKind kind) : kind(kind) {}
    virtual ~HandleBase() = default;
    HandleKind kind;
};

struct FileHandle final : HandleBase
{
    explicit FileHandle(int descriptor) : HandleBase(HandleKind::File), descriptor(descriptor) {}
    int descriptor;
};

struct MappingHandle final : HandleBase
{
    MappingHandle(int descriptor, bool writable)
        : HandleBase(HandleKind::Mapping), descriptor(descriptor), writable(writable)
    {
    }
    int descriptor;
    bool writable;
};

struct EventHandle final : HandleBase
{
    EventHandle(bool manual_reset, bool signaled)
        : HandleBase(HandleKind::Event), manual_reset(manual_reset), signaled(signaled)
    {
    }
    std::mutex mutex;
    std::condition_variable condition;
    bool manual_reset;
    bool signaled;
};

inline std::mutex mapped_views_mutex;
// Built on first use, so that it does not depend on the order of the initializers.
inline std::unordered_map<void*, std::size_t>& mapped_views()
{
    static std::unordered_map<void*, std::size_t> views;
    return views;
}
}

inline HANDLE CreateFile(LPCSTR path, DWORD access, DWORD, void*, DWORD creation, DWORD, HANDLE)
{
    if (!path)
        return INVALID_HANDLE_VALUE;
    std::vector<char> normalized(path, path + std::strlen(path) + 1);
    convert_path_separators(normalized.data());
    int flags = (access & GENERIC_WRITE) ? O_RDWR : O_RDONLY;
    if (creation == CREATE_ALWAYS)
        flags |= O_CREAT | O_TRUNC;
    const int descriptor = open_file(normalized.data(), flags);
    if (descriptor < 0)
        return INVALID_HANDLE_VALUE;
    return new xray_posix_detail::FileHandle(descriptor);
}

inline HANDLE CreateEvent(void*, BOOL manual_reset, BOOL initial_state, LPCSTR)
{
    return new xray_posix_detail::EventHandle(manual_reset != FALSE, initial_state != FALSE);
}

inline BOOL SetEvent(HANDLE handle)
{
    if (!handle || handle == INVALID_HANDLE_VALUE)
        return FALSE;
    auto* base = static_cast<xray_posix_detail::HandleBase*>(handle);
    if (base->kind != xray_posix_detail::HandleKind::Event)
        return FALSE;
    auto* event = static_cast<xray_posix_detail::EventHandle*>(base);
    // Notify under the lock: a waiter may close the handle as soon as it returns.
    std::scoped_lock lock(event->mutex);
    event->signaled = true;
    if (event->manual_reset)
        event->condition.notify_all();
    else
        event->condition.notify_one();
    return TRUE;
}

inline BOOL ResetEvent(HANDLE handle)
{
    if (!handle || handle == INVALID_HANDLE_VALUE)
        return FALSE;
    auto* base = static_cast<xray_posix_detail::HandleBase*>(handle);
    if (base->kind != xray_posix_detail::HandleKind::Event)
        return FALSE;
    auto* event = static_cast<xray_posix_detail::EventHandle*>(base);
    std::scoped_lock lock(event->mutex);
    event->signaled = false;
    return TRUE;
}

inline DWORD WaitForSingleObject(HANDLE handle, DWORD milliseconds)
{
    if (!handle || handle == INVALID_HANDLE_VALUE)
        return WAIT_FAILED;
    auto* base = static_cast<xray_posix_detail::HandleBase*>(handle);
    if (base->kind != xray_posix_detail::HandleKind::Event)
        return WAIT_FAILED;
    auto* event = static_cast<xray_posix_detail::EventHandle*>(base);
    std::unique_lock lock(event->mutex);
    bool ready = event->signaled;
    if (!ready && milliseconds == INFINITE)
    {
        event->condition.wait(lock, [event] { return event->signaled; });
        ready = true;
    }
    else if (!ready && milliseconds != 0)
    {
        ready = event->condition.wait_for(lock, std::chrono::milliseconds(milliseconds),
            [event] { return event->signaled; });
    }
    if (!ready)
        return WAIT_TIMEOUT;
    if (!event->manual_reset)
        event->signaled = false;
    return WAIT_OBJECT_0;
}

inline DWORD GetFileSize(HANDLE handle, DWORD*)
{
    if (!handle || handle == INVALID_HANDLE_VALUE)
        return 0xffffffffu;
    auto* base = static_cast<xray_posix_detail::HandleBase*>(handle);
    if (base->kind != xray_posix_detail::HandleKind::File)
        return 0xffffffffu;
    struct stat info{};
    const int descriptor = static_cast<xray_posix_detail::FileHandle*>(base)->descriptor;
    return fstat(descriptor, &info) == 0 ? static_cast<DWORD>(info.st_size) : 0xffffffffu;
}

inline HANDLE CreateFileMapping(HANDLE file, void*, DWORD protection, DWORD, DWORD, LPCSTR)
{
    if (!file || file == INVALID_HANDLE_VALUE)
        return INVALID_HANDLE_VALUE;
    auto* base = static_cast<xray_posix_detail::HandleBase*>(file);
    if (base->kind != xray_posix_detail::HandleKind::File)
        return INVALID_HANDLE_VALUE;
    const int descriptor = static_cast<xray_posix_detail::FileHandle*>(base)->descriptor;
    return new xray_posix_detail::MappingHandle(descriptor, protection == PAGE_READWRITE);
}

inline LPVOID MapViewOfFile(HANDLE mapping, DWORD access, DWORD offset_high, DWORD offset_low, SIZE_T bytes)
{
    if (!mapping || mapping == INVALID_HANDLE_VALUE)
        return nullptr;
    auto* base = static_cast<xray_posix_detail::HandleBase*>(mapping);
    if (base->kind != xray_posix_detail::HandleKind::Mapping)
        return nullptr;
    auto* map = static_cast<xray_posix_detail::MappingHandle*>(base);
    const std::uint64_t offset = (static_cast<std::uint64_t>(offset_high) << 32) | offset_low;
    if (bytes == 0)
    {
        struct stat info{};
        if (fstat(map->descriptor, &info) != 0 || offset >= static_cast<std::uint64_t>(info.st_size))
            return nullptr;
        bytes = static_cast<SIZE_T>(static_cast<std::uint64_t>(info.st_size) - offset);
    }
    const bool writable = map->writable || access == FILE_MAP_ALL_ACCESS;
    void* view = mmap(nullptr, bytes, writable ? (PROT_READ | PROT_WRITE) : PROT_READ,
        MAP_SHARED, map->descriptor, static_cast<off_t>(offset));
    if (view == MAP_FAILED)
        return nullptr;
    std::scoped_lock lock(xray_posix_detail::mapped_views_mutex);
    xray_posix_detail::mapped_views().emplace(view, bytes);
    return view;
}

inline BOOL UnmapViewOfFile(LPCVOID view)
{
    if (!view)
        return FALSE;
    std::scoped_lock lock(xray_posix_detail::mapped_views_mutex);
    const auto found = xray_posix_detail::mapped_views().find(const_cast<void*>(view));
    if (found == xray_posix_detail::mapped_views().end())
        return FALSE;
    const int result = munmap(const_cast<void*>(view), found->second);
    xray_posix_detail::mapped_views().erase(found);
    return result == 0;
}

inline BOOL CloseHandle(HANDLE handle)
{
    if (!handle || handle == INVALID_HANDLE_VALUE)
        return FALSE;
    auto* base = static_cast<xray_posix_detail::HandleBase*>(handle);
    if (base->kind == xray_posix_detail::HandleKind::File)
        close(static_cast<xray_posix_detail::FileHandle*>(base)->descriptor);
    delete base;
    return TRUE;
}

inline HANDLE GetCurrentProcess()
{
    return reinterpret_cast<HANDLE>(static_cast<std::intptr_t>(-2));
}

inline BOOL GetProcessAffinityMask(HANDLE, DWORD_PTR* process_mask, DWORD_PTR* system_mask)
{
    if (!process_mask || !system_mask)
        return FALSE;
    cpu_set_t affinity{};
    CPU_ZERO(&affinity);
    if (sched_getaffinity(0, sizeof(affinity), &affinity) != 0)
        return FALSE;
    DWORD_PTR mask = 0;
    for (unsigned cpu = 0; cpu < sizeof(mask) * CHAR_BIT && cpu < CPU_SETSIZE; ++cpu)
    {
        if (CPU_ISSET(cpu, &affinity))
            mask |= DWORD_PTR{1} << cpu;
    }
    *process_mask = mask;
    *system_mask = mask;
    return TRUE;
}

inline DWORD GetFileAttributes(LPCSTR path)
{
    struct stat info{};
    if (!path || stat(native_path(path), &info) != 0)
        return INVALID_FILE_ATTRIBUTES;
    return (info.st_mode & S_IWUSR) ? FILE_ATTRIBUTE_NORMAL : FILE_ATTRIBUTE_READONLY;
}

inline BOOL SetFileAttributes(LPCSTR path, DWORD attributes)
{
    const native_path native(path);
    struct stat info{};
    if (!path || stat(native, &info) != 0)
        return FALSE;
    mode_t mode = info.st_mode;
    if (attributes & FILE_ATTRIBUTE_READONLY)
        mode &= ~(S_IWUSR | S_IWGRP | S_IWOTH);
    else
        mode |= S_IWUSR;
    return chmod(native, mode) == 0;
}

inline BOOL IsBadReadPtr(LPCVOID pointer, UINT_PTR size)
{
    return pointer == nullptr && size != 0;
}

inline errno_t _sopen_s(int* output, LPCSTR path, int flags, int, int)
{
    if (!output)
        return EINVAL;
    *output = open_file(path, flags);
    return *output < 0 ? errno : 0;
}

#define filelength _filelength
#define _stat stat

inline DWORD SetFilePointer(HANDLE handle, LONG distance, LONG*, DWORD origin)
{
    if (!handle || handle == INVALID_HANDLE_VALUE)
        return INVALID_SET_FILE_POINTER;
    auto* base = static_cast<xray_posix_detail::HandleBase*>(handle);
    if (base->kind != xray_posix_detail::HandleKind::File)
        return INVALID_SET_FILE_POINTER;
    const off_t result = lseek(static_cast<xray_posix_detail::FileHandle*>(base)->descriptor, distance, origin);
    return result < 0 ? INVALID_SET_FILE_POINTER : static_cast<DWORD>(result);
}

inline BOOL ReadFile(HANDLE handle, LPVOID destination, DWORD size, DWORD* read_bytes, void*)
{
    if (!handle || handle == INVALID_HANDLE_VALUE)
        return FALSE;
    auto* base = static_cast<xray_posix_detail::HandleBase*>(handle);
    if (base->kind != xray_posix_detail::HandleKind::File)
        return FALSE;
    const ssize_t result = read(static_cast<xray_posix_detail::FileHandle*>(base)->descriptor, destination, size);
    if (read_bytes)
        *read_bytes = result < 0 ? 0u : static_cast<DWORD>(result);
    return result >= 0;
}

inline int _rmdir(const char* path)
{
    if (!path)
        return -1;
    std::vector<char> normalized(path, path + std::strlen(path) + 1);
    convert_path_separators(normalized.data());
    return rmdir(normalized.data());
}

inline int MessageBox(HWND, LPCSTR text, LPCSTR caption, UINT)
{
    std::fprintf(stderr, "%s: %s\n", caption ? caption : "Error", text ? text : "");
    return 0;
}

struct _finddata64i32_t
{
    unsigned attrib{};
    std::time_t time_create{};
    std::time_t time_access{};
    std::time_t time_write{};
    long size{};
    char name[MAX_PATH]{};
};
using _finddata_t = _finddata64i32_t;

namespace xray_posix_detail
{
struct FindState
{
    glob_t matches{};
    std::size_t next{};
};

inline bool fill_find_data(const char* path, _finddata_t& output)
{
    struct stat info{};
    if (stat(path, &info) != 0)
        return false;

    const char* leaf = std::strrchr(path, '/');
    leaf = leaf ? leaf + 1 : path;
    output = {};
    output.attrib = S_ISDIR(info.st_mode) ? _A_SUBDIR : 0;
    if (leaf[0] == '.')
        output.attrib |= _A_HIDDEN;
    output.time_create = info.st_ctime;
    output.time_access = info.st_atime;
    output.time_write = info.st_mtime;
    output.size = static_cast<long>(info.st_size);
    std::snprintf(output.name, sizeof(output.name), "%s", leaf);
    return true;
}
}

inline std::intptr_t _findfirst(const char* pattern, _finddata_t* output)
{
    if (!pattern || !output)
        return -1;

    std::vector<char> normalized(pattern, pattern + std::strlen(pattern) + 1);
    convert_path_separators(normalized.data());
    if (std::strlen(normalized.data()) >= 3)
    {
        char* suffix = normalized.data() + std::strlen(normalized.data()) - 3;
        if (std::strcmp(suffix, "*.*") == 0)
            suffix[1] = '\0';
    }

    auto* state = new xray_posix_detail::FindState();
    if (glob(normalized.data(), GLOB_PERIOD, nullptr, &state->matches) != 0)
    {
        delete state;
        return -1;
    }

    while (state->next < state->matches.gl_pathc)
    {
        const char* path = state->matches.gl_pathv[state->next++];
        if (xray_posix_detail::fill_find_data(path, *output))
            return reinterpret_cast<std::intptr_t>(state);
    }

    globfree(&state->matches);
    delete state;
    return -1;
}

inline int _findnext(std::intptr_t handle, _finddata_t* output)
{
    if (handle == -1 || !output)
        return -1;
    auto* state = reinterpret_cast<xray_posix_detail::FindState*>(handle);
    while (state->next < state->matches.gl_pathc)
    {
        const char* path = state->matches.gl_pathv[state->next++];
        if (xray_posix_detail::fill_find_data(path, *output))
            return 0;
    }
    return -1;
}

inline int _findclose(std::intptr_t handle)
{
    if (handle == -1)
        return -1;
    auto* state = reinterpret_cast<xray_posix_detail::FindState*>(handle);
    globfree(&state->matches);
    delete state;
    return 0;
}
