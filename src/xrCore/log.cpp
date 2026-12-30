#include "stdafx.h"
#pragma hdrstop

#include <time.h>
#include "resource.h"
#include "log.h"
#include "FS_internal.h"

#include <atomic>
#include <chrono>
#include <ctime>
#include <iomanip>
#include <sstream>
#include <string>
#if defined(XR_PLATFORM_POSIX)
#include <fcntl.h>
#include <unistd.h>
#endif

#include "profiler.h"

XRCORE_API BOOL LogExecCB = TRUE;
static string_path logFName = "engine.log";
static string_path log_file_name = "engine.log";
static BOOL no_log = TRUE;
#ifdef PROFILE_CRITICAL_SECTIONS
static xrCriticalSection logCS(MUTEX_PROFILE_ID(log));
static xrCriticalSection flushCS(MUTEX_PROFILE_ID(flush_log));
#else // PROFILE_CRITICAL_SECTIONS
static xrCriticalSection logCS;
static xrCriticalSection flushCS;
#endif // PROFILE_CRITICAL_SECTIONS
static xr_vector<xr_string> LogFile;
// The lines of LogFile that are in the file, and where the last of them starts there.
// That one can still get a number, see AddOne().
static size_t lines_in_file = 0;
static long last_line_in_file = 0;
static LogCallback LogCB = 0;

#if defined(XR_PLATFORM_POSIX)
// A copy of the last lines for CompleteLogAfterCrash(). The positions count all
// bytes since the start.
static char recent_lines[64 * 1024];
static std::atomic<u64> recent_end = 0;
static std::atomic<u64> recent_in_file = 0;
static std::atomic<bool> writing_file = false;
static std::atomic<bool> crashed = false;
static std::atomic<int> crash_file = -1;

static void remember_line(const char* line)
{
	u64 end = recent_end.load(std::memory_order_relaxed);
	const auto add = [&end](char value) { recent_lines[end++ % sizeof(recent_lines)] = value; };
	while (*line)
		add(*line++);
	add('\r');
	add('\n');
	recent_end.store(end, std::memory_order_release);
}

int CompleteLogAfterCrash()
{
	// Another thread must not replace the file from now on. If one does so right
	// now, it gets half a second to finish.
	crashed = true;
	for (int wait = 0; wait != 50 && writing_file; ++wait)
		usleep(10000);

	const int file = crash_file;
	const u64 end = recent_end.load(std::memory_order_acquire);
	const u64 oldest = end > sizeof(recent_lines) ? end - sizeof(recent_lines) : 0;
	u64 position = writing_file ? 0 : recent_in_file.load();
	if (position < oldest)
	{
		const char gap[] = "\r\n! [some lines are missing here]\r\n";
		(void)!write(file, gap, sizeof(gap) - 1);
		position = oldest;
	}
	while (position < end)
	{
		const size_t offset = position % sizeof(recent_lines);
		const size_t size = std::min<u64>(end - position, sizeof(recent_lines) - offset);
		(void)!write(file, recent_lines + offset, size);
		position += size;
	}
	return file;
}
#endif

// The file, if it still has the lines that were written before.
static FILE* open_written_log()
{
	FILE* file = fopen(native_path(logFName), "r+b");
	if (file && (fseek(file, 0, SEEK_END) != 0 || ftell(file) < last_line_in_file))
	{
		fclose(file);
		file = nullptr;
	}
	return file;
}

// Adds what is new, because a long game has a long log.
void FlushLog()
{
	PROF_EVENT();

	if (!no_log)
	{
		PROF_EVENT("Flushing");
		xrCriticalSectionGuard guard(flushCS);
#if defined(XR_PLATFORM_POSIX)
		if (crashed)
			return;
		writing_file = true;
		u64 end = 0;
#endif
		FILE* file = lines_in_file ? open_written_log() : nullptr;
		if (!file)
		{
			IWriter* empty = FS.w_open(logFName);
			FS.w_close(empty);
			lines_in_file = 0;
			last_line_in_file = 0;
			file = open_written_log();
		}
		if (file)
		{
			// Not held while the file locator is used, because that writes to the log.
			logCS.Enter();
			long position = last_line_in_file;
			bool written = fseek(file, position, SEEK_SET) == 0;
			for (size_t line = lines_in_file ? lines_in_file - 1 : 0; line < LogFile.size(); ++line)
			{
				const xr_string& text = LogFile[line];
				last_line_in_file = position;
				written &= fwrite(text.data(), 1, text.size(), file) == text.size() && fwrite("\r\n", 1, 2, file) == 2;
				position += static_cast<long>(text.size()) + 2;
			}
			lines_in_file = LogFile.size();
#if defined(XR_PLATFORM_POSIX)
			end = recent_end;
#endif
			logCS.Leave();
			written &= fclose(file) == 0;
			if (!written)
				lines_in_file = 0; // Start again next time.
		}
#if defined(XR_PLATFORM_POSIX)
		recent_in_file = end;
		writing_file = false;
#endif
	}
}

std::string getCurrentTimeStamp(LPCSTR format = "%d.%m.%Y %H:%M:%S") {
	using namespace std::chrono;

	// get current time
	auto now = system_clock::now();

	// get number of milliseconds for the current second
	// (remainder after division into seconds)
	auto ms = duration_cast<milliseconds>(now.time_since_epoch()) % 1000;

	// convert to std::time_t in order to convert to std::tm (broken time)
	auto timer = system_clock::to_time_t(now);

	// convert to broken time
	std::tm bt = *std::localtime(&timer);

	std::ostringstream oss;

	oss << std::put_time(&bt, format); // HH:MM:SS
	oss << '.' << std::setfill('0') << std::setw(3) << ms.count();

	return oss.str();
}

std::string timeInDMYHMSMMM()
{
	return getCurrentTimeStamp("%d.%m.%Y %H:%M:%S");
}

std::string timeInHMSMMM()
{
	return getCurrentTimeStamp("%H:%M:%S");
}

BOOL logTimestamps = FALSE;
enum Console_mark : int;
extern bool is_console_mark(Console_mark type);

void AddOne(const char* split)
{

	logCS.Enter();

#ifdef DEBUG
    OutputDebugString(split);
    OutputDebugString("\n");
#endif

	// DUMP_PHASE;
	{
		// demonized: add timestamps to log
		std::string t = split;
		if (logTimestamps) {
			std::string c = "";
			if (t.length() > 0 && is_console_mark((Console_mark)t[0])) {
				c += t[0];
				c += " ";
				t.erase(0, 1);
			}
			t = c + "[" + timeInHMSMMM() + "] " + t;
		}
		static std::string last_str;
		static int items_count;

		if (last_str == t && !LogFile.empty())
		{
			xr_string tmp = t.c_str();

			if (items_count == 0)
				items_count = 2;
			else
				items_count++;

			tmp += " [";
			tmp += std::to_string(items_count).c_str();
			tmp += "]";

			LogFile.erase(LogFile.end()-1);
			LogFile.push_back(xr_string(tmp.c_str()));
		}
		else
		{
			// DUMP_PHASE;
			LogFile.push_back(xr_string(t.c_str()));
			last_str = t;
			items_count = 0;
		}
	}

#if defined(XR_PLATFORM_POSIX)
	remember_line(split);
#endif

#if defined(XRAY_TRACY)
	if (split[0] == '!' || split[0] == '~')
	{
		using xray::profiler::Severity;
		xray::profiler::message(split[0] == '!' ? Severity::Error : Severity::Warning, split);
	}
#endif

	//exec CallBack
	if (LogExecCB && LogCB)LogCB(split);

	logCS.Leave();
}

void Log(const char* s)
{
	int i, j;

	u32 length = xr_strlen(s);
	PSTR split = (PSTR)_alloca((length + 1) * sizeof(char));
	for (i = 0, j = 0; s[i] != 0; i++)
	{
		if (s[i] == '\n')
		{
			split[j] = 0; // end of line
			if (split[0] == 0)
			{
				split[0] = ' ';
				split[1] = 0;
			}
			AddOne(split);
			j = 0;
		}
		else
		{
			split[j++] = s[i];
		}
	}
	split[j] = 0;
	AddOne(split);
}

void fixed_list_overflow(const char* signature)
{
	Msg("! A list with a fixed capacity is full, so elements are lost: %s", signature);
}

void __cdecl Msg(const char* format, ...)
{
	va_list mark;
	string2048 buf;
	va_start(mark, format);
	int sz = _vsnprintf(buf, sizeof(buf) - 1, format, mark);
	buf[sizeof(buf) - 1] = 0;
	va_end(mark);
	if (sz) Log(buf);
}

void Log(const char* msg, const char* dop)
{
	if (!dop)
	{
		Log(msg);
		return;
	}

	u32 buffer_size = (xr_strlen(msg) + 1 + xr_strlen(dop) + 1) * sizeof(char);
	PSTR buf = (PSTR)_alloca(buffer_size);
	strconcat(buffer_size, buf, msg, " ", dop);
	Log(buf);
}

void Log(const char* msg, u32 dop)
{
	u32 buffer_size = (xr_strlen(msg) + 1 + 10 + 1) * sizeof(char);
	PSTR buf = (PSTR)_alloca(buffer_size);

	xr_sprintf(buf, buffer_size, "%s %d", msg, dop);
	Log(buf);
}

void Log(const char* msg, int dop)
{
	u32 buffer_size = (xr_strlen(msg) + 1 + 11 + 1) * sizeof(char);
	PSTR buf = (PSTR)_alloca(buffer_size);

	xr_sprintf(buf, buffer_size, "%s %i", msg, dop);
	Log(buf);
}

void Log(const char* msg, float dop)
{
	// actually, float string representation should be no more, than 40 characters,
	// but we will count with slight overhead
	u32 buffer_size = (xr_strlen(msg) + 1 + 64 + 1) * sizeof(char);
	PSTR buf = (PSTR)_alloca(buffer_size);

	xr_sprintf(buf, buffer_size, "%s %f", msg, dop);
	Log(buf);
}

void Log(const char* msg, const Fvector& dop)
{
	u32 buffer_size = (xr_strlen(msg) + 2 + 3 * (64 + 1) + 1) * sizeof(char);
	PSTR buf = (PSTR)_alloca(buffer_size);

	xr_sprintf(buf, buffer_size, "%s (%f,%f,%f)", msg, VPUSH(dop));
	Log(buf);
}

void Log(const char* msg, const Fmatrix& dop)
{
	u32 buffer_size = (xr_strlen(msg) + 2 + 4 * (4 * (64 + 1) + 1) + 1) * sizeof(char);
	PSTR buf = (PSTR)_alloca(buffer_size);

	xr_sprintf(buf, buffer_size, "%s:\n%f,%f,%f,%f\n%f,%f,%f,%f\n%f,%f,%f,%f\n%f,%f,%f,%f\n",
	           msg,
	           dop.i.x, dop.i.y, dop.i.z, dop._14_,
	           dop.j.x, dop.j.y, dop.j.z, dop._24_,
	           dop.k.x, dop.k.y, dop.k.z, dop._34_,
	           dop.c.x, dop.c.y, dop.c.z, dop._44_
	);
	Log(buf);
}

void LogWinErr(const char* msg, long err_code)
{
	Msg("%s: %s", msg, Debug.error2string(err_code));
}

LogCallback SetLogCB(LogCallback cb)
{
	LogCallback result = LogCB;
	LogCB = cb;
	return (result);
}

LPCSTR log_name()
{
	return (log_file_name);
}

void InitLog()
{
	LogFile.reserve(10000);
}

void CreateLog(BOOL nl)
{
	no_log = nl;
	strconcat(sizeof(log_file_name), log_file_name, Core.ApplicationName, "_", Core.UserName, ".log");
	if (FS.path_exist("$logs$"))
		FS.update_path(logFName, "$logs$", log_file_name);
	if (!no_log)
	{
		//Alun: Backup existing log
		xr_string backup_logFName = EFS.ChangeFileExt(logFName, ".bkp");
		FS.file_rename(logFName, backup_logFName.c_str(), true);
		//-Alun
		IWriter* f = FS.w_open(logFName);
		if (f == NULL)
		{
			MessageBox(NULL, "Can't create log file.", "Error", MB_ICONERROR);
			abort();
		}
		FS.w_close(f);
#if defined(XR_PLATFORM_POSIX)
		crash_file = open_file(native_path(logFName), O_WRONLY | O_APPEND | O_BINARY);
#endif
	}
}

void CloseLog(void)
{
	FlushLog();
	ClearLog();
#if defined(XR_PLATFORM_POSIX)
	const int file = crash_file.exchange(-1);
	if (file >= 0)
		close(file);
#endif
}

u32 LogLineCount()
{
	xrCriticalSectionGuard guard(logCS);
	return LogFile.size();
}

bool LogLine(u32 index, xr_string& line)
{
	xrCriticalSectionGuard guard(logCS);
	if (index >= LogFile.size())
		return false;
	line = LogFile[index];
	return true;
}

void ClearLog()
{
	xrCriticalSectionGuard file_guard(flushCS);
	xrCriticalSectionGuard guard(logCS);
	LogFile.clear();
	lines_in_file = 0;
}

xr_string FormatString(LPCSTR fmt, ...)
{
	va_list mark;
	string2048 buf;
	va_start(mark, fmt);
	int sz = _vsnprintf(buf, sizeof(buf) - 1, fmt, mark);
	buf[sizeof(buf) - 1] = 0;
	va_end(mark);
	if (sz) return xr_string(buf);
	return xr_string("");
}
