// xrCore.cpp : Defines the entry point for the DLL application.
//
#ifdef XR_MODULES
#include <malloc.h>
#include <stdio.h>
#include <sys/types.h>
#include <unistd.h>
#include "xrModules.h"
import std.compat;
import xr.core;
#endif
#ifndef XR_MODULES
#include "stdafx.h"
#endif
#pragma hdrstop

#if defined(_WIN32) && !defined(XRAY_PORTABLE_WINDOWS)
#include <mmsystem.h>
#include <objbase.h>
#else
#include <pwd.h>
#include <sys/types.h>
#include <unistd.h>
#endif
#ifndef XR_MODULES
#include "xrCore.h"
#endif

#pragma comment(lib,"winmm.lib")

#ifdef DEBUG
# include <malloc.h>
#endif // DEBUG

#include<fstream>
#include <iostream>
#include <string>

#if defined(XR_PLATFORM_POSIX)
namespace
{
xr_string posix_command_line()
{
#if defined(_WIN32)
	xr_string result;
	for (int index = 0; index < __argc; ++index)
	{
		result += __argv[index];
		result += ' ';
	}
#else
	std::ifstream stream("/proc/self/cmdline", std::ios::binary);
	xr_string result((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
	for (char& character : result)
	{
		if (character == '\0')
			character = ' ';
	}
#endif
	return result;
}
}
#endif

XRCORE_API xrCore Core;
extern XRCORE_API u32 build_id;
extern XRCORE_API LPCSTR build_date;

namespace CPU
{
	extern void Detect();
};

static u32 init_counter = 0;

//extern char g_application_path[256];

//. extern xr_vector<shared_str>* LogFile;

// demonized: print modded exes version
extern int get_modded_exes_version();
extern xr_string get_modded_exes_version_string();
extern LPCSTR get_modded_exes_name();
extern std::string timeInDMYHMSMMM();

void xrCore::_initialize(LPCSTR _ApplicationName, LogCallback cb, BOOL init_fs, LPCSTR fs_fname)
{
	xr_strcpy(ApplicationName, _ApplicationName);
	if (0 == init_counter)
	{
#ifdef XRCORE_STATIC
        _clear87();
        _control87(_PC_53, _MCW_PC);
        _control87(_RC_CHOP, _MCW_RC);
        _control87(_RC_NEAR, _MCW_RC);
        _control87(_MCW_EM, _MCW_EM);
#endif
		// Init COM so we can use CoCreateInstance
		// HRESULT co_res =
		#if defined(XR_PLATFORM_POSIX)
		const xr_string command_line = posix_command_line();
		Params = xr_strdup(command_line.c_str());
		#else
		Params = xr_strdup(GetCommandLine());
		#endif
		xr_strlwr(Params);
		#if defined(_WIN32) && !defined(XRAY_PORTABLE_WINDOWS)
		if (!strstr(Params, "-editor"))
			CoInitializeEx(NULL, COINIT_MULTITHREADED);
		#endif

		string_path fn, dr, di;

		// application path
		#if defined(XR_PLATFORM_POSIX)
		const ssize_t path_length = readlink("/proc/self/exe", fn, sizeof(fn) - 1);
		if (path_length > 0)
		{
			fn[path_length] = '\0';
			char* separator = strrchr(fn, '/');
			if (separator)
				separator[1] = '\0';
			xr_strcpy(ApplicationPath, fn);
		}
		else
			xr_strcpy(ApplicationPath, "./");
		#else
		GetModuleFileName(GetModuleHandle(MODULE_NAME), fn, sizeof(fn));
		_splitpath(fn, dr, di, 0, 0);
		strconcat(sizeof(ApplicationPath), ApplicationPath, dr, di);
		#endif

		//        xr_strcpy(g_application_path, sizeof(g_application_path), ApplicationPath);

		#if defined(XR_PLATFORM_POSIX)
		if (!getcwd(WorkingPath, sizeof(WorkingPath)))
			xr_strcpy(WorkingPath, ".");
		#else
		GetCurrentDirectory(sizeof(WorkingPath), WorkingPath);
		#endif

		// User/Comp Name
		#if defined(XR_PLATFORM_POSIX)
		if (const passwd* user = getpwuid(geteuid()))
			xr_strcpy(UserName, user->pw_name);
		else
			xr_strcpy(UserName, "unknown");
		if (gethostname(CompName, sizeof(CompName)) != 0)
			xr_strcpy(CompName, "unknown");
		CompName[sizeof(CompName) - 1] = '\0';
		#else
		DWORD sz_user = sizeof(UserName);
		GetUserName(UserName, &sz_user);

		DWORD sz_comp = sizeof(CompName);
		GetComputerName(CompName, &sz_comp);
		#endif

		// Mathematics & PSI detection
		CPU::Detect();

		Memory._initialize(strstr(Params, "-mem_debug") ? TRUE : FALSE);

		DUMP_PHASE;

		InitLog();
		_initialize_cpu();

		// Debug._initialize ();

		rtc_initialize();

		time_t _time = time(NULL);
		tm* time = localtime(&_time);
		april1 = time ? (time->tm_mday == 1 && time->tm_mon == 3) : false;

		xr_FS = xr_new<CLocatorAPI>();

		xr_EFS = xr_new<EFS_Utils>();
		//. R_ASSERT (co_res==S_OK);

		//Load cmd line from file if it exists
		std::ifstream cmdlineTxt;
		char path_A[MAX_PATH];
		strcpy(path_A, Core.ApplicationPath);
		#if defined(XR_PLATFORM_POSIX)
		strcat(path_A, "../commandline.txt");
		#else
		strcat(path_A, "\\..\\commandline.txt");
		#endif
		cmdlineTxt.open(path_A);
		
		if (!cmdlineTxt)
		{
			cmdlineTxt.close();
			strcpy(path_A, Core.WorkingPath);
			#if defined(XR_PLATFORM_POSIX)
			strcat(path_A, "/commandline.txt");
			#else
			strcat(path_A, "\\commandline.txt");
			#endif
			cmdlineTxt.open(path_A);
		}

		if (cmdlineTxt)
		{
			Msg("Found commandline file!");
			std::string line;
			std::string params = Params;
			params += ' ';
			while (std::getline(cmdlineTxt, line))
			{
				params += line;
				params += ' ';
			}
			Params = xr_strdup(params.c_str());
		}
		cmdlineTxt.close();
	}
	if (init_fs)
	{
		u32 flags = 0;
		if (0 != strstr(Params, "-build")) flags |= CLocatorAPI::flBuildCopy;
		if (0 != strstr(Params, "-ebuild")) flags |= CLocatorAPI::flBuildCopy | CLocatorAPI::flEBuildCopy;
#ifdef DEBUG
        if (strstr(Params, "-cache")) flags |= CLocatorAPI::flCacheFiles;
        else flags &= ~CLocatorAPI::flCacheFiles;
#endif // DEBUG
		flags |= CLocatorAPI::flScanAppRoot;

#ifndef ELocatorAPIH
		if (0 != strstr(Params, "-file_activity")) flags |= CLocatorAPI::flDumpFileActivity;
#endif
		FS._initialize(flags, 0, fs_fname);
		Msg("'%s' build %d, %s\n", "xrCore", build_id, build_date);

		// demonized: Print modded exes version
		Msg("%s version %s\n", get_modded_exes_name(), get_modded_exes_version_string().c_str());
		Msg("Game started: %s\n", timeInDMYHMSMMM().c_str());
		EFS._initialize();
#ifdef DEBUG
        Msg("Process heap 0x%08x", GetProcessHeap());
#endif // DEBUG
	}
	SetLogCB(cb);
	init_counter++;
}

#include "compression_ppmd_stream.h"
extern compression::ppmd::stream* trained_model;
void xrCore::_destroy()
{
	--init_counter;
	if (0 == init_counter)
	{
		FS._destroy();
		EFS._destroy();
		xr_delete(xr_FS);
		xr_delete(xr_EFS);

		if (trained_model)
		{
			void* buffer = trained_model->buffer();
			xr_free(buffer);
			xr_delete(trained_model);
		}
		xr_free(Params);
		Memory._destroy();
	}
}

#if !defined(XRCORE_STATIC) && defined(_WIN32) && !defined(XRAY_PORTABLE_WINDOWS)

//. why ???
//BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD ul_reason_for_call, LPVOID lpvReserved)
BOOL DllMainXrCore(HANDLE hinstDLL, DWORD ul_reason_for_call, LPVOID lpvReserved)
{
	switch (ul_reason_for_call)
	{
	case DLL_PROCESS_ATTACH:
		{
			_clear87();
			_control87(_PC_53, _MCW_PC);
			_control87(_RC_CHOP, _MCW_RC);
			_control87(_RC_NEAR, _MCW_RC);
			_control87(_MCW_EM, _MCW_EM);
		}
		//. LogFile.reserve (256);
		break;
	case DLL_THREAD_ATTACH:
		if (!strstr(GetCommandLine(), "-editor"))
			CoInitializeEx(NULL, COINIT_MULTITHREADED);
		timeBeginPeriod(1);
		break;
	case DLL_THREAD_DETACH:
		break;
	case DLL_PROCESS_DETACH:
#ifdef USE_MEMORY_MONITOR
        memory_monitor::flush_each_time(true);
#endif // USE_MEMORY_MONITOR
		break;
	}
	return TRUE;
}
#endif // !XRCORE_STATIC && _WIN32
