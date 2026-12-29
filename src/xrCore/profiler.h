#pragma once

// Profiler backends
#define PROFILER_NONE   (0)
#define PROFILER_OPTICK (1)
#define PROFILER_TRACY  (2)

// Set active profiler backend
#if !defined(XRCORE_PROFILER)
#if defined(XRAY_TRACY)
    #define XRCORE_PROFILER PROFILER_TRACY
#else
    #define XRCORE_PROFILER PROFILER_NONE
#endif
//  #define XRCORE_PROFILER PROFILER_OPTICK
#endif

// Implement profiler macro interface
#if XRCORE_PROFILER == PROFILER_OPTICK
#	include "../3rd party/optick-git/src/optick.h"
#	define PROF_THREAD(Name) OPTICK_THREAD(Name)
#	define PROF_START_CAPTURE() OPTICK_START_CAPTURE()
#	define PROF_STOP_CAPTURE() OPTICK_STOP_CAPTURE()
#	define PROF_SAVE_CAPTURE(Name) OPTICK_SAVE_CAPTURE(Name)
#	define PROF_FRAME(Name) OPTICK_FRAME(Name)
#	define PROF_EVENT(Name) OPTICK_EVENT(Name)
#	define START_PROFILE(a) { PROF_EVENT(a)
#	define STOP_PROFILE		}
#	define START_PROFILE_HOT(a) START_PROFILE(a)
#	define PROF_EVENT_HOT(Name) PROF_EVENT(Name)
#elif XRCORE_PROFILER == PROFILER_TRACY
#	include "../xrProfiler/Profiler.h"
#	define PROF_JOIN_(a, b) a##b
#	define PROF_JOIN(a, b) PROF_JOIN_(a, b)
	// thread_name() has already done that.
#	define PROF_THREAD(Name)
#	define PROF_START_CAPTURE()
#	define PROF_STOP_CAPTURE()
#	define PROF_SAVE_CAPTURE(Name)
#	define PROF_FRAME(Name) xray::profiler::begin_frame();
	// The name must be a literal. Without one, the function names the zone.
#	define PROF_EVENT(...) \
		static constexpr xray::profiler::SourceLocation PROF_JOIN(prof_source_, __LINE__) = { \
			xray::profiler::zone_name(__func__ __VA_OPT__(, ) __VA_ARGS__), __func__, __FILE__, __LINE__, 0}; \
		const xray::profiler::Zone PROF_JOIN(prof_zone_, __LINE__)(PROF_JOIN(prof_source_, __LINE__));
	// For a function with parts that no scope separates. PROF_NEXT ends the
	// last part and begins another.
#	define PROF_PARTS(Var, Name) \
		static constexpr xray::profiler::SourceLocation PROF_JOIN(prof_source_, __LINE__) = { \
			Name, __func__, __FILE__, __LINE__, 0}; \
		xray::profiler::Zone Var(PROF_JOIN(prof_source_, __LINE__));
#	define PROF_NEXT(Var, Name) { \
		static constexpr xray::profiler::SourceLocation prof_source = {Name, __func__, __FILE__, __LINE__, 0}; \
		Var.next(prof_source); }
#	define PROF_END(Var) Var.end();
#	define START_PROFILE(a) { PROF_EVENT(a)
#	define STOP_PROFILE		}
	// These run so often that measuring them would take longer than they do.
#	define START_PROFILE_HOT(a) {
#	define PROF_EVENT_HOT(Name)
#else
#	define START_PROFILE(a) {
#	define STOP_PROFILE		}

#	define PROF_THREAD(Name)
#	define PROF_START_CAPTURE()
#	define PROF_STOP_CAPTURE()
#	define PROF_SAVE_CAPTURE(Name)
#	define PROF_FRAME(Name)
#	define PROF_EVENT(...)
#	define PROF_PARTS(Var, Name)
#	define PROF_NEXT(Var, Name)
#	define PROF_END(Var)
#	define PROF_EVENT_DYNAMIC(...) {};
#	define START_PROFILE_HOT(a) {
#	define PROF_EVENT_HOT(Name)
#endif
