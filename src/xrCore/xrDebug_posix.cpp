#ifdef XR_MODULES
#include <execinfo.h>
#include <pthread.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <ucontext.h>
#include <unistd.h>
#include "xrModules.h"
import std.compat;
import xr.core;
#endif
#ifndef XR_MODULES
#include "stdafx.h"
#endif
#pragma hdrstop

#ifndef XR_MODULES
#include "xrDebug.h"
#endif

#include <atomic>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <utility>
#include <execinfo.h>
#include <pthread.h>
#include <signal.h>
#include <unistd.h>
#if !defined(_WIN32)
#include <ucontext.h>
#endif

void debug_on_thread_spawn();

XRCORE_API xrDebug Debug;

namespace crash_saving
{
void (*save_impl)() = nullptr;
BOOL enabled = TRUE;

void save();
}

typedef void (*full_memory_stats_callback_type)();
XRCORE_API full_memory_stats_callback_type g_full_memory_stats_callback = nullptr;
XRCORE_API string_path g_bug_report_file = {};

namespace
{
string512 g_last_resource_context = {};

// Static objects are created on the main thread.
const pthread_t main_thread = pthread_self();
bool memory_damaged = false;

bool on_main_thread()
{
	return pthread_self() == main_thread;
}

// Everything from here to install_signal_handler() runs in a signal handler. The
// heap or any lock may be unusable, so there are only system calls and the stack.
class CrashText
{
	char text[512];
	size_t length = 0;

public:
	CrashText& operator<<(const char* value)
	{
		while (*value && length != sizeof(text))
			text[length++] = *value++;
		return *this;
	}

	CrashText& operator<<(int value)
	{
		char digits[12];
		size_t count = 0;
		unsigned rest = value < 0 ? 0u - value : value;
		do
			digits[count++] = char('0' + rest % 10);
		while (rest /= 10);
		if (value < 0)
			digits[count++] = '-';
		while (count && length != sizeof(text))
			text[length++] = digits[--count];
		return *this;
	}

	CrashText& operator<<(const void* address)
	{
		*this << "0x";
		const auto value = reinterpret_cast<uintptr_t>(address);
		for (int shift = sizeof(value) * 8 - 4; shift >= 0; shift -= 4)
			if (length != sizeof(text))
				text[length++] = "0123456789abcdef"[value >> shift & 15];
		return *this;
	}

	void write_to(int log_file) const
	{
		(void)!write(STDERR_FILENO, text, length);
		if (log_file >= 0)
			(void)!write(log_file, text, length);
	}
};

void write_stack(int log_file, void* signal_context)
{
#if defined(__linux__) && defined(__x86_64__)
	const auto* context = static_cast<const ucontext_t*>(signal_context);
	(CrashText() << "!   at " << reinterpret_cast<void*>(context->uc_mcontext.gregs[REG_RIP]) << "\r\n")
		.write_to(log_file);
#endif
#if !defined(_WIN32)
	// backtrace() needs a lock of the dynamic linker. If the crash has left it
	// locked, the alarm ends the game instead of a hang. All else is written by now.
	signal(SIGALRM, SIG_DFL);
	alarm(5);
#endif
	void* frames[62];
	const int count = backtrace(frames, int(std::size(frames)));
	backtrace_symbols_fd(frames, count, STDERR_FILENO);
	if (log_file >= 0)
		backtrace_symbols_fd(frames, count, log_file);
#if !defined(_WIN32)
	alarm(0);
#endif
}

void terminate_from_signal(int signal_number, siginfo_t* signal_info, void* context)
{
#if defined(_WIN32)
	// The handler has a thread of its own after a stack overflow.
	constexpr const char* other_thread = "another thread, or a stack overflow on any thread";
#else
	constexpr const char* other_thread = "another thread";
#endif
	static std::atomic_flag entered;
	static std::atomic<bool> reporting;
	static pthread_t reporting_thread;
	if (!entered.test_and_set())
	{
		reporting_thread = pthread_self();
		reporting = true;
		const int log_file = CompleteLogAfterCrash();
		(CrashText() << "! fatal POSIX signal " << signal_number << ", code "
			<< (signal_info ? signal_info->si_code : 0) << ", address "
			<< (signal_info ? signal_info->si_addr : nullptr) << ", "
			<< (on_main_thread() ? "main thread" : other_thread) << "\r\n! Stack:\r\n").write_to(log_file);
		write_stack(log_file, context);
	}
	else if (!reporting || pthread_self() != reporting_thread)
	{
		// The thread that crashed first is about to end the process.
		for (;;)
			usleep(100000);
	}

	// Return from a kernel-generated hardware fault so the original instruction
	// faults again with its address and register context intact.
	// Re-raise externally generated signals to preserve their normal behavior.
	signal(signal_number, SIG_DFL);
	bool hardware_fault = signal_number == SIGSEGV || signal_number == SIGILL || signal_number == SIGFPE;
#if !defined(_WIN32)
	hardware_fault = hardware_fault || signal_number == SIGBUS;
#endif
	hardware_fault = hardware_fault && signal_info && signal_info->si_code > 0;
	if (!hardware_fault && std::raise(signal_number) != 0)
		std::_Exit(128 + signal_number);
}

void install_signal_handler(int signal_number)
{
	struct sigaction action = {};
	action.sa_sigaction = terminate_from_signal;
	sigemptyset(&action.sa_mask);
#if defined(_WIN32)
	action.sa_flags = SA_SIGINFO | SA_RESETHAND;
#else
	action.sa_flags = SA_SIGINFO | SA_ONSTACK;
#endif
	if (sigaction(signal_number, &action, nullptr) != 0)
	{
		Msg("! failed to install POSIX signal handler for signal %d: %s",
			signal_number, std::strerror(errno));
	}
}
}

void xrDebug::record_win32_resource_context(
	LPCSTR api, LPCSTR module, LPCSTR resource_type, LPCSTR resource_name)
{
	xr_sprintf(
		g_last_resource_context,
		sizeof(g_last_resource_context),
		"api=%s module=%s type=%s name=%s",
		api ? api : "<unknown>",
		module ? module : "<unknown>",
		resource_type ? resource_type : "<unknown>",
		resource_name ? resource_name : "<unknown>");
}

void xrDebug::record_win32_resource_context(LPCSTR api, LPCSTR module, LPCSTR resource_type, int resource_id)
{
	string32 resource_name;
	xr_sprintf(resource_name, sizeof(resource_name), "#%d", resource_id);
	record_win32_resource_context(api, module, resource_type, resource_name);
}

LPCSTR xrDebug::win32_resource_context() const
{
	return g_last_resource_context;
}

void LogStackTrace(LPCSTR header)
{
	if (header)
		Msg("%s", header);
	Msg("! native stack trace is not yet available");
}

void xrDebug::gather_info(
	const char* expression, const char* description, const char* argument0, const char* argument1,
	const char* file, int line, const char* function, LPSTR assertion_info, u32 assertion_info_size)
{
	xr_sprintf(
		assertion_info,
		assertion_info_size,
		"FATAL ERROR\n\nExpression : %s\nFunction   : %s\nFile       : %s\nLine       : %d\nDescription: %s\nArgument 0 : %s\nArgument 1 : %s\n",
		expression ? expression : "<no expression>",
		function ? function : "<unknown>",
		file ? file : "<unknown>",
		line,
		description ? description : "<none>",
		argument0 ? argument0 : "<none>",
		argument1 ? argument1 : "<none>");

	Msg("%s", assertion_info);
	FlushLog();
}

void crash_saving::save()
{
	if (!enabled || !save_impl)
		return;
	if (!on_main_thread() || memory_damaged)
	{
		Msg("! No crash save, because %s", memory_damaged ? "the memory is damaged" : "another thread has failed");
		return;
	}
	// An error during the save must not start another one.
	std::exchange(save_impl, nullptr)();
}

void xrDebug::backend(
	const char* expression, const char* description, const char* argument0, const char* argument1,
	const char* file, int line, const char* function, bool& ignore_always)
{
	string4096 assertion_info;
	gather_info(
		expression, description, argument0, argument1, file, line, function,
		assertion_info, sizeof(assertion_info));
	// The checks of the memory use this word.
	memory_damaged = memory_damaged || (description && strstr(description, "CorePanic"));
	crash_saving::save();
	if (handler)
		handler();
	ignore_always = false;
	std::abort();
}

void xrDebug::do_exit(const std::string& message)
{
	Msg("! %s", message.c_str());
	FlushLog();
	std::exit(EXIT_FAILURE);
}

LPCSTR xrDebug::error2string(long code)
{
	static string1024 description;
	const char* system_description = std::strerror(static_cast<int>(code));
	xr_strcpy(description, system_description ? system_description : "unknown error");
	return description;
}

void xrDebug::error(long code, const char* expression, const char* file, int line, const char* function, bool& ignore_always)
{
	backend(expression, error2string(code), nullptr, nullptr, file, line, function, ignore_always);
}

void xrDebug::error(long code, const char* expression, const char* argument, const char* file, int line,
	const char* function, bool& ignore_always)
{
	backend(expression, error2string(code), argument, nullptr, file, line, function, ignore_always);
}

void xrDebug::fail(const char* expression, const char* file, int line, const char* function, bool& ignore_always)
{
	backend(expression, "assertion failed", nullptr, nullptr, file, line, function, ignore_always);
}

void xrDebug::fail(const char* expression, const std::string& description, const char* file, int line,
	const char* function, bool& ignore_always)
{
	backend(expression, description.c_str(), nullptr, nullptr, file, line, function, ignore_always);
}

void xrDebug::fail(const char* expression, const char* description, const char* file, int line,
	const char* function, bool& ignore_always)
{
	backend(expression, description, nullptr, nullptr, file, line, function, ignore_always);
}

void xrDebug::fail(const char* expression, const char* description, const char* argument, const char* file,
	int line, const char* function, bool& ignore_always)
{
	backend(expression, description, argument, nullptr, file, line, function, ignore_always);
}

void xrDebug::fail(const char* expression, const char* description, const char* argument0, const char* argument1,
	const char* file, int line, const char* function, bool& ignore_always)
{
	backend(expression, description, argument0, argument1, file, line, function, ignore_always);
}

#define XR_POSIX_SOFT_FAIL_BODY(format, ...) \
	do { if (!ignore_verify) Msg("! VERIFY_FAILED: %s[%d] {%s} " format, file, line, function, __VA_ARGS__); } while (false)

bool ignore_verify = true;

void xrDebug::soft_fail(LPCSTR expression, LPCSTR file, int line, LPCSTR function)
{
	XR_POSIX_SOFT_FAIL_BODY("%s", expression);
}

void xrDebug::soft_fail(LPCSTR expression, const std::string& description, LPCSTR file, int line, LPCSTR function)
{
	XR_POSIX_SOFT_FAIL_BODY("%s %s", expression, description.c_str());
}

void xrDebug::soft_fail(LPCSTR expression, LPCSTR description, LPCSTR file, int line, LPCSTR function)
{
	XR_POSIX_SOFT_FAIL_BODY("%s %s", expression, description);
}

void xrDebug::soft_fail(LPCSTR expression, LPCSTR description, LPCSTR argument, LPCSTR file, int line, LPCSTR function)
{
	XR_POSIX_SOFT_FAIL_BODY("%s %s %s", expression, description, argument);
}

void xrDebug::soft_fail(LPCSTR expression, LPCSTR description, LPCSTR argument0, LPCSTR argument1,
	LPCSTR file, int line, LPCSTR function)
{
	XR_POSIX_SOFT_FAIL_BODY("%s %s %s %s", expression, description, argument0, argument1);
}

void xrDebug::soft_fail(LPCSTR expression, LPCSTR description, LPCSTR argument0, LPCSTR argument1, LPCSTR argument2,
	LPCSTR file, int line, LPCSTR function)
{
	XR_POSIX_SOFT_FAIL_BODY("%s %s %s %s %s", expression, description, argument0, argument1, argument2);
}

#undef XR_POSIX_SOFT_FAIL_BODY

void __cdecl xrDebug::fatal(const char* file, int line, const char* function, const char* format, ...)
{
	string1024 description;
	va_list arguments;
	va_start(arguments, format);
	vsnprintf(description, sizeof(description), format, arguments);
	va_end(arguments);
	bool ignore_always = false;
	backend(nullptr, "fatal error", description, nullptr, file, line, function, ignore_always);
}

int out_of_memory_handler(size_t size)
{
	Msg("* [x-ray]: out of memory requesting %llu bytes", static_cast<unsigned long long>(size));
	if (g_full_memory_stats_callback)
		g_full_memory_stats_callback();
	FlushLog();
	return 1;
}

void xrDebug::_initialize(const bool& dedicated)
{
	(void)dedicated;
	handler = nullptr;
	m_on_dialog = nullptr;
	*g_bug_report_file = '\0';
	debug_on_thread_spawn();
#if !defined(_WIN32)
	// The first call loads a library, which a signal handler must not do.
	void* frame;
	backtrace(&frame, 1);
	install_signal_handler(SIGBUS);
#endif
	install_signal_handler(SIGABRT);
	install_signal_handler(SIGFPE);
	install_signal_handler(SIGILL);
	install_signal_handler(SIGSEGV);
	install_signal_handler(SIGTERM);
}

void xrDebug::_destroy()
{
}

void debug_on_thread_spawn()
{
#if !defined(_WIN32)
	constexpr size_t signal_stack_size = 64 * 1024;
	// After a stack overflow, a signal handler needs another stack.
	struct SignalStack
	{
		char* const memory = static_cast<char*>(std::malloc(signal_stack_size));
		SignalStack()
		{
			const stack_t stack = {.ss_sp = memory, .ss_flags = 0, .ss_size = signal_stack_size};
			if (memory)
				sigaltstack(&stack, nullptr);
		}
		~SignalStack()
		{
			const stack_t none = {.ss_sp = nullptr, .ss_flags = SS_DISABLE, .ss_size = 0};
			sigaltstack(&none, nullptr);
			std::free(memory);
		}
	};
	thread_local SignalStack signal_stack;
	(void)signal_stack;
#endif
}
