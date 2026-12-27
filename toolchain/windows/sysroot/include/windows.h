#ifndef XW_WINDOWS_H
#define XW_WINDOWS_H
/* Only the Win32 surface used by libc++, libunwind, LuaJIT and src/ (public API docs). */
#include <_xw.h>
#include <stdint.h>
#define WINAPI
#define CALLBACK
#define APIENTRY
#define NTAPI
#define WINBASEAPI
#define CONST const
#define VOID void
#ifndef TRUE
#define TRUE 1
#define FALSE 0
#endif
#define _WIN32_WINNT_WIN10 0x0A00
typedef int BOOL, INT; typedef unsigned char BYTE, BOOLEAN, UCHAR; typedef unsigned short WORD, USHORT; typedef unsigned long DWORD, ULONG; typedef long LONG; typedef unsigned int UINT;
typedef char CHAR, CCHAR; typedef short SHORT; typedef wchar_t WCHAR; typedef long long LONGLONG, LONG64, INT64; typedef unsigned long long ULONGLONG, ULONG64, DWORD64, UINT64;
typedef intptr_t INT_PTR, LONG_PTR; typedef uintptr_t UINT_PTR, ULONG_PTR, DWORD_PTR, SIZE_T; typedef LONG_PTR SSIZE_T;
typedef void *PVOID, *LPVOID, *HANDLE; typedef const void* LPCVOID; typedef HANDLE HMODULE, HINSTANCE, HLOCAL, HWND, HKEY; typedef HANDLE* PHANDLE;
typedef char *LPSTR, *PSTR; typedef const char *LPCSTR, *PCSTR; typedef WCHAR *LPWSTR, *PWSTR; typedef const WCHAR *LPCWSTR, *PCWSTR;
typedef BOOL* LPBOOL; typedef BYTE *PBYTE, *LPBYTE; typedef DWORD *PDWORD, *LPDWORD; typedef LONG *PLONG; typedef ULONG64* PULONG64; typedef DWORD64* PDWORD64; typedef LONG HRESULT, NTSTATUS, LSTATUS;
typedef INT_PTR (*FARPROC)(void);
#define INVALID_HANDLE_VALUE ((HANDLE)(LONG_PTR)-1)
#define MAX_PATH 260
#define INFINITE 0xffffffffu
#define WAIT_OBJECT_0 0u
#define WAIT_TIMEOUT 258u
#define WAIT_FAILED 0xffffffffu
#define FLS_OUT_OF_INDEXES 0xffffffffu
#define MAXIMUM_REPARSE_DATA_BUFFER_SIZE 16384
#define DECLSPEC_ALIGN(x) __attribute__((aligned(x)))
typedef union { struct { DWORD LowPart; LONG HighPart; }; struct { DWORD LowPart; LONG HighPart; } u; LONGLONG QuadPart; } LARGE_INTEGER, *PLARGE_INTEGER;
typedef union { struct { DWORD LowPart, HighPart; }; struct { DWORD LowPart, HighPart; } u; ULONGLONG QuadPart; } ULARGE_INTEGER, *PULARGE_INTEGER;
typedef struct { DWORD dwLowDateTime, dwHighDateTime; } FILETIME, *LPFILETIME;
typedef struct { DWORD nLength; LPVOID lpSecurityDescriptor; BOOL bInheritHandle; } SECURITY_ATTRIBUTES, *LPSECURITY_ATTRIBUTES;
typedef struct { ULONG_PTR Internal, InternalHigh; union { struct { DWORD Offset, OffsetHigh; }; PVOID Pointer; }; HANDLE hEvent; } OVERLAPPED, *LPOVERLAPPED;
typedef struct { PVOID Ptr; } SRWLOCK, *PSRWLOCK, CONDITION_VARIABLE, *PCONDITION_VARIABLE; typedef union { PVOID Ptr; } INIT_ONCE, *PINIT_ONCE;
#define SRWLOCK_INIT {0}
typedef struct { PVOID DebugInfo; LONG LockCount, RecursionCount; HANDLE OwningThread, LockSemaphore; ULONG_PTR SpinCount; } CRITICAL_SECTION, *LPCRITICAL_SECTION;
typedef BOOL (*PINIT_ONCE_FN)(PINIT_ONCE, PVOID, PVOID*); typedef void (*PFLS_CALLBACK_FUNCTION)(PVOID); typedef void (*PIMAGE_TLS_CALLBACK)(PVOID, DWORD, PVOID);
typedef struct { DWORD dwOemId, dwPageSize; LPVOID lpMinimumApplicationAddress, lpMaximumApplicationAddress; DWORD_PTR dwActiveProcessorMask; DWORD dwNumberOfProcessors, dwProcessorType, dwAllocationGranularity; WORD wProcessorLevel, wProcessorRevision; } SYSTEM_INFO, *LPSYSTEM_INFO;
typedef struct { DWORD dwLength, dwMemoryLoad; ULONGLONG ullTotalPhys, ullAvailPhys, ullTotalPageFile, ullAvailPageFile, ullTotalVirtual, ullAvailVirtual, ullAvailExtendedVirtual; } MEMORYSTATUSEX, *LPMEMORYSTATUSEX;
/* ---- exceptions / x64 context */
#include "_xw_nt.h"
/* ---- files */
#define GENERIC_READ 0x80000000u
#define GENERIC_WRITE 0x40000000u
#define DELETE 0x00010000u
#define FILE_READ_DATA 0x0001
#define FILE_READ_ATTRIBUTES 0x0080
#define FILE_WRITE_ATTRIBUTES 0x0100
#define FILE_SHARE_READ 1
#define FILE_SHARE_WRITE 2
#define FILE_SHARE_DELETE 4
#define CREATE_NEW 1
#define CREATE_ALWAYS 2
#define OPEN_EXISTING 3
#define OPEN_ALWAYS 4
#define FILE_BEGIN 0
#define FILE_CURRENT 1
#define FILE_END 2
#define FILE_ATTRIBUTE_READONLY 0x1
#define FILE_ATTRIBUTE_HIDDEN 0x2
#define FILE_ATTRIBUTE_DIRECTORY 0x10
#define FILE_ATTRIBUTE_NORMAL 0x80
#define FILE_ATTRIBUTE_REPARSE_POINT 0x400
#define INVALID_FILE_ATTRIBUTES 0xffffffffu
#define FILE_FLAG_BACKUP_SEMANTICS 0x02000000
#define FILE_FLAG_OPEN_REPARSE_POINT 0x00200000
#define FILE_NAME_NORMALIZED 0
#define VOLUME_NAME_DOS 0
#define MOVEFILE_REPLACE_EXISTING 1
#define MOVEFILE_COPY_ALLOWED 2
#define MOVEFILE_WRITE_THROUGH 8
#define SYMBOLIC_LINK_FLAG_DIRECTORY 1
#define SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE 2
#define FORMAT_MESSAGE_ALLOCATE_BUFFER 0x100
#define FORMAT_MESSAGE_IGNORE_INSERTS 0x200
#define FORMAT_MESSAGE_FROM_SYSTEM 0x1000
#define IO_REPARSE_TAG_SYMLINK 0xA000000Cu
#define IO_REPARSE_TAG_MOUNT_POINT 0xA0000003u
#define PAGE_NOACCESS 0x01
#define PAGE_READONLY 0x02
#define PAGE_READWRITE 0x04
#define PAGE_WRITECOPY 0x08
#define PAGE_EXECUTE_READ 0x20
#define PAGE_EXECUTE_READWRITE 0x40
#define MEM_COMMIT 0x1000
#define MEM_RESERVE 0x2000
#define MEM_RELEASE 0x8000
#define MEM_TOP_DOWN 0x100000
#define FILE_MAP_COPY 1
#define FILE_MAP_WRITE 2
#define FILE_MAP_READ 4
#define LOCALE_NAME_MAX_LENGTH 85
#define LOCALE_IDEFAULTCODEPAGE 0x0000000B
#define LOCALE_IDEFAULTANSICODEPAGE 0x00001004
#define CP_ACP 0
#define CP_OEMCP 1
#define CP_UTF8 65001
#define MB_ERR_INVALID_CHARS 8
#define WC_ERR_INVALID_CHARS 0x80
#define STD_INPUT_HANDLE ((DWORD)-10)
#define STD_OUTPUT_HANDLE ((DWORD)-11)
#define STD_ERROR_HANDLE ((DWORD)-12)
#define TLS_OUT_OF_INDEXES 0xffffffffu
typedef struct { DWORD dwFileAttributes; FILETIME ftCreationTime, ftLastAccessTime, ftLastWriteTime; DWORD nFileSizeHigh, nFileSizeLow, dwReserved0, dwReserved1; WCHAR cFileName[MAX_PATH]; WCHAR cAlternateFileName[14]; } WIN32_FIND_DATAW, *LPWIN32_FIND_DATAW;
typedef WIN32_FIND_DATAW WIN32_FIND_DATA;
typedef struct { DWORD dwFileAttributes; FILETIME ftCreationTime, ftLastAccessTime, ftLastWriteTime; DWORD dwVolumeSerialNumber, nFileSizeHigh, nFileSizeLow, nNumberOfLinks, nFileIndexHigh, nFileIndexLow; } BY_HANDLE_FILE_INFORMATION, *LPBY_HANDLE_FILE_INFORMATION;
typedef enum { FileBasicInfo = 0, FileStandardInfo = 1, FileDispositionInfo = 4, FileAttributeTagInfo = 9, FileIdInfo = 18, FileDispositionInfoEx = 21 } FILE_INFO_BY_HANDLE_CLASS;
typedef struct { LARGE_INTEGER CreationTime, LastAccessTime, LastWriteTime, ChangeTime; DWORD FileAttributes; } FILE_BASIC_INFO;
typedef struct { LARGE_INTEGER AllocationSize, EndOfFile; DWORD NumberOfLinks; BOOLEAN DeletePending, Directory; } FILE_STANDARD_INFO;
typedef struct { DWORD FileAttributes, ReparseTag; } FILE_ATTRIBUTE_TAG_INFO; typedef struct { BOOLEAN DeleteFile; } FILE_DISPOSITION_INFO;
typedef struct { BYTE Identifier[16]; } FILE_ID_128; typedef struct { ULONGLONG VolumeSerialNumber; FILE_ID_128 FileId; } FILE_ID_INFO;
typedef enum { GetFileExInfoStandard } GET_FILEEX_INFO_LEVELS;
#include <winerror.h>
XW_BEGIN
DWORD GetLastError(void); void SetLastError(DWORD);
DWORD GetModuleFileNameW(HMODULE, LPWSTR, DWORD); HMODULE LoadLibraryA(LPCSTR); HMODULE LoadLibraryW(LPCWSTR); BOOL SetThreadPriority(HANDLE, int); void DebugBreak(void); HANDLE CreateFileA(LPCSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE); HMODULE LoadLibraryExA(LPCSTR, HANDLE, DWORD); FARPROC GetProcAddress(HMODULE, LPCSTR); BOOL FreeLibrary(HMODULE); HMODULE GetModuleHandleA(LPCSTR); HMODULE GetModuleHandleW(LPCWSTR); BOOL GetModuleHandleExA(DWORD, LPCSTR, HMODULE*); DWORD GetModuleFileNameA(HMODULE, LPSTR, DWORD);
HANDLE GetCurrentProcess(void); DWORD GetCurrentProcessId(void); DWORD GetCurrentThreadId(void); HANDLE GetCurrentThread(void); DWORD GetThreadId(HANDLE); BOOL CloseHandle(HANDLE); DWORD WaitForSingleObject(HANDLE, DWORD); DWORD WaitForSingleObjectEx(HANDLE, DWORD, BOOL); BOOL SwitchToThread(void); void Sleep(DWORD);
XW_NORETURN void ExitProcess(UINT); BOOL TerminateProcess(HANDLE, UINT); BOOL GetProcessAffinityMask(HANDLE, DWORD_PTR*, DWORD_PTR*); DWORD_PTR SetThreadAffinityMask(HANDLE, DWORD_PTR);
void AcquireSRWLockExclusive(PSRWLOCK); void AcquireSRWLockShared(PSRWLOCK); BOOLEAN TryAcquireSRWLockExclusive(PSRWLOCK); void ReleaseSRWLockExclusive(PSRWLOCK); void ReleaseSRWLockShared(PSRWLOCK);
void InitializeCriticalSection(LPCRITICAL_SECTION); void EnterCriticalSection(LPCRITICAL_SECTION); BOOL TryEnterCriticalSection(LPCRITICAL_SECTION); void LeaveCriticalSection(LPCRITICAL_SECTION); void DeleteCriticalSection(LPCRITICAL_SECTION);
void WakeConditionVariable(PCONDITION_VARIABLE); void WakeAllConditionVariable(PCONDITION_VARIABLE); BOOL SleepConditionVariableSRW(PCONDITION_VARIABLE, PSRWLOCK, DWORD, ULONG);
BOOL InitOnceExecuteOnce(PINIT_ONCE, PINIT_ONCE_FN, PVOID, LPVOID*); DWORD FlsAlloc(PFLS_CALLBACK_FUNCTION); PVOID FlsGetValue(DWORD); BOOL FlsSetValue(DWORD, PVOID);
void GetSystemInfo(LPSYSTEM_INFO); BOOL GlobalMemoryStatusEx(LPMEMORYSTATUSEX); void GetSystemTimeAsFileTime(LPFILETIME); void GetSystemTimePreciseAsFileTime(LPFILETIME); BOOL QueryPerformanceCounter(LARGE_INTEGER*); BOOL QueryPerformanceFrequency(LARGE_INTEGER*); ULONGLONG GetTickCount64(void); DWORD GetTickCount(void);
LPVOID VirtualAlloc(LPVOID, SIZE_T, DWORD, DWORD); BOOL VirtualFree(LPVOID, SIZE_T, DWORD); BOOL VirtualProtect(LPVOID, SIZE_T, DWORD, PDWORD); BOOL FlushInstructionCache(HANDLE, LPCVOID, SIZE_T); HLOCAL LocalFree(HLOCAL);
HANDLE CreateFileW(LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE); BOOL ReadFile(HANDLE, LPVOID, DWORD, LPDWORD, LPOVERLAPPED); BOOL WriteFile(HANDLE, LPCVOID, DWORD, LPDWORD, LPOVERLAPPED); BOOL FlushFileBuffers(HANDLE);
HANDLE CreateFileMappingW(HANDLE, LPSECURITY_ATTRIBUTES, DWORD, DWORD, DWORD, LPCWSTR); LPVOID MapViewOfFile(HANDLE, DWORD, DWORD, DWORD, SIZE_T); BOOL UnmapViewOfFile(LPCVOID);
BOOL GetFileInformationByHandle(HANDLE, LPBY_HANDLE_FILE_INFORMATION); BOOL GetFileInformationByHandleEx(HANDLE, FILE_INFO_BY_HANDLE_CLASS, LPVOID, DWORD); BOOL SetFileInformationByHandle(HANDLE, FILE_INFO_BY_HANDLE_CLASS, LPVOID, DWORD); BOOL GetFileSizeEx(HANDLE, PLARGE_INTEGER); BOOL SetFilePointerEx(HANDLE, LARGE_INTEGER, PLARGE_INTEGER, DWORD); BOOL SetEndOfFile(HANDLE); BOOL SetFileTime(HANDLE, const FILETIME*, const FILETIME*, const FILETIME*);
DWORD GetFinalPathNameByHandleW(HANDLE, LPWSTR, DWORD, DWORD); DWORD GetFileAttributesW(LPCWSTR); BOOL SetFileAttributesW(LPCWSTR, DWORD); DWORD GetCurrentDirectoryW(DWORD, LPWSTR); BOOL SetCurrentDirectoryW(LPCWSTR); DWORD GetTempPathW(DWORD, LPWSTR); DWORD GetFullPathNameW(LPCWSTR, DWORD, LPWSTR, LPWSTR*);
BOOL CreateDirectoryW(LPCWSTR, LPSECURITY_ATTRIBUTES); BOOL RemoveDirectoryW(LPCWSTR); BOOL DeleteFileW(LPCWSTR); BOOL MoveFileExW(LPCWSTR, LPCWSTR, DWORD); BOOL CopyFileW(LPCWSTR, LPCWSTR, BOOL); BOOLEAN CreateSymbolicLinkW(LPCWSTR, LPCWSTR, DWORD); BOOL CreateHardLinkW(LPCWSTR, LPCWSTR, LPSECURITY_ATTRIBUTES);
HANDLE FindFirstFileW(LPCWSTR, LPWIN32_FIND_DATAW); BOOL FindNextFileW(HANDLE, LPWIN32_FIND_DATAW); BOOL FindClose(HANDLE); BOOL GetDiskFreeSpaceExW(LPCWSTR, PULARGE_INTEGER, PULARGE_INTEGER, PULARGE_INTEGER); BOOL DeviceIoControl(HANDLE, DWORD, LPVOID, DWORD, LPVOID, DWORD, LPDWORD, LPOVERLAPPED);
int MultiByteToWideChar(UINT, DWORD, LPCSTR, int, LPWSTR, int); int WideCharToMultiByte(UINT, DWORD, LPCWSTR, int, LPSTR, int, LPCSTR, LPBOOL); BOOL AreFileApisANSI(void); UINT GetACP(void); int GetLocaleInfoEx(LPCWSTR, DWORD, LPWSTR, int); DWORD FormatMessageA(DWORD, LPCVOID, DWORD, DWORD, LPSTR, DWORD, va_list*); DWORD FormatMessageW(DWORD, LPCVOID, DWORD, DWORD, LPWSTR, DWORD, va_list*);
HANDLE GetStdHandle(DWORD); BOOL GetConsoleMode(HANDLE, LPDWORD); BOOL WriteConsoleW(HANDLE, LPCVOID, DWORD, LPDWORD, LPVOID); void OutputDebugStringA(LPCSTR); BOOL IsDebuggerPresent(void);
void RaiseException(DWORD, DWORD, DWORD, const ULONG_PTR*); PVOID AddVectoredExceptionHandler(ULONG, PVECTORED_EXCEPTION_HANDLER); LPTOP_LEVEL_EXCEPTION_FILTER SetUnhandledExceptionFilter(LPTOP_LEVEL_EXCEPTION_FILTER);
void RtlUnwindEx(PVOID, PVOID, PEXCEPTION_RECORD, PVOID, PCONTEXT, PUNWIND_HISTORY_TABLE); void RtlCaptureContext(PCONTEXT); void RtlRestoreContext(PCONTEXT, PEXCEPTION_RECORD); PRUNTIME_FUNCTION RtlLookupFunctionEntry(DWORD64, PDWORD64, PUNWIND_HISTORY_TABLE);
PEXCEPTION_ROUTINE RtlVirtualUnwind(DWORD, DWORD64, DWORD64, PRUNTIME_FUNCTION, PCONTEXT, PVOID*, PDWORD64, PKNONVOLATILE_CONTEXT_POINTERS);
BOOL FlsFree(DWORD); BOOL SetThreadStackGuarantee(ULONG*); HANDLE CreateThread(LPSECURITY_ATTRIBUTES, SIZE_T, DWORD (*)(LPVOID), LPVOID, DWORD, LPDWORD); BOOL GetComputerNameA(LPSTR, LPDWORD);
XW_END
#define CopyFile CopyFileW
#define CreateFile CreateFileA
#define THREAD_PRIORITY_TIME_CRITICAL 15
#define FILE_FLAG_DELETE_ON_CLOSE 0x04000000
#endif
