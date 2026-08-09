#include "stdafx.h"
#pragma hdrstop

#include "xrDebug.h"

#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <signal.h>

XRCORE_API xrDebug Debug;

namespace crash_saving
{
void (*save_impl)() = nullptr;
BOOL enabled = TRUE;

void save()
{
	if (enabled && save_impl)
		save_impl();
}
}

typedef void (*full_memory_stats_callback_type)();
XRCORE_API full_memory_stats_callback_type g_full_memory_stats_callback = nullptr;
XRCORE_API string_path g_bug_report_file = {};

namespace
{
string512 g_last_resource_context = {};

void terminate_from_signal(int signal_number, siginfo_t* signal_info, void*)
{
	Msg("! fatal POSIX signal %d, code %d, address %p",
		signal_number,
		signal_info ? signal_info->si_code : 0,
		signal_info ? signal_info->si_addr : nullptr);
	FlushLog();

	// SA_RESETHAND restored the default disposition before entering this
	// handler. Return from a kernel-generated hardware fault so the original
	// instruction faults again with its address and register context intact.
	// Re-raise externally generated signals to preserve their normal behavior.
	const bool hardware_fault = signal_info && signal_info->si_code > 0 &&
		(signal_number == SIGSEGV || signal_number == SIGILL || signal_number == SIGFPE);
	if (!hardware_fault && std::raise(signal_number) != 0)
		std::_Exit(128 + signal_number);
}

void install_signal_handler(int signal_number)
{
	struct sigaction action = {};
	action.sa_sigaction = terminate_from_signal;
	sigemptyset(&action.sa_mask);
	action.sa_flags = SA_SIGINFO | SA_RESETHAND;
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

void xrDebug::backend(
	const char* expression, const char* description, const char* argument0, const char* argument1,
	const char* file, int line, const char* function, bool& ignore_always)
{
	crash_saving::save();
	string4096 assertion_info;
	gather_info(
		expression, description, argument0, argument1, file, line, function,
		assertion_info, sizeof(assertion_info));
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
}
