#ifndef logH
#define logH

#define VPUSH(a) ((a).x), ((a).y), ((a).z)

#include "printf_format.h"

XR_PRINTF_FORMAT(1, 2) void XRCORE_API __cdecl Msg(LPCSTR format, ...);
void XRCORE_API Log(LPCSTR msg);
void XRCORE_API Log(LPCSTR msg);
void XRCORE_API Log(LPCSTR msg, LPCSTR dop);
void XRCORE_API Log(LPCSTR msg, u32 dop);
void XRCORE_API Log(LPCSTR msg, int dop);
void XRCORE_API Log(LPCSTR msg, float dop);
void XRCORE_API Log(LPCSTR msg, const Fvector& dop);
void XRCORE_API Log(LPCSTR msg, const Fmatrix& dop);
void XRCORE_API LogWinErr(LPCSTR msg, long err_code);

typedef void (*LogCallback)(LPCSTR string);
LogCallback XRCORE_API SetLogCB(LogCallback cb);
void XRCORE_API CreateLog(BOOL no_log = FALSE);
void InitLog();
void CloseLog();
void XRCORE_API FlushLog();
#if defined(XR_PLATFORM_POSIX)
// For a signal handler. Adds the lines that are not in the log file yet, without
// heap, locks and stdio, and returns the open file, or -1 without a log.
int CompleteLogAfterCrash();
#endif

// Any thread can write to the log, so its lines are only handed out as copies.
u32 XRCORE_API LogLineCount();
bool XRCORE_API LogLine(u32 index, xr_string& line); // false if there is no such line
void XRCORE_API ClearLog();
extern XRCORE_API BOOL LogExecCB;

XR_PRINTF_FORMAT(1, 2) xr_string FormatString(LPCSTR fmt, ...);

#endif
