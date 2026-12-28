#ifdef XR_MODULES
#include "xrModules.h"
import std.compat;
import xr.core;
#endif
#ifndef XR_MODULES
#include "stdafx.h"
#endif
#include "profiler.h"
#if defined(_WIN32) && !defined(XRAY_PORTABLE_WINDOWS)
#include <synchapi.h>
#endif

#ifdef PROFILE_CRITICAL_SECTIONS
static add_profile_portion_callback add_profile_portion = 0;
void set_add_profile_portion(add_profile_portion_callback callback)
{
    add_profile_portion = callback;
}

struct profiler
{
    u64 m_time;
    LPCSTR m_timer_id;

    IC profiler::profiler(LPCSTR timer_id)
    {
        if (!add_profile_portion)
            return;

        m_timer_id = timer_id;
        m_time = CPU::QPC();
    }

    IC profiler::~profiler()
    {
        if (!add_profile_portion)
            return;

        u64 time = CPU::QPC();
        (*add_profile_portion)(m_timer_id, time - m_time);
    }
};
#endif // PROFILE_CRITICAL_SECTIONS

#ifdef PROFILE_CRITICAL_SECTIONS
xrCriticalSection::xrCriticalSection(LPCSTR id) : m_id(id)
#else // PROFILE_CRITICAL_SECTIONS
xrCriticalSection::xrCriticalSection()
#endif // PROFILE_CRITICAL_SECTIONS
{
#if defined(XR_PLATFORM_POSIX)
	pmutex = xr_new<std::recursive_mutex>();
#else
	pmutex = xr_alloc<CRITICAL_SECTION>(1);
	InitializeCriticalSection((CRITICAL_SECTION*)pmutex);
#endif
}

xrCriticalSection::~xrCriticalSection()
{
#if defined(XR_PLATFORM_POSIX)
	xr_delete(static_cast<std::recursive_mutex*>(pmutex));
#else
	DeleteCriticalSection((CRITICAL_SECTION*)pmutex);
	xr_free(pmutex);
#endif
}

#ifdef DEBUG
extern void OutputDebugStackTrace(const char* header);
#endif // DEBUG

void xrCriticalSection::Enter()
{
#ifdef PROFILE_CRITICAL_SECTIONS
# if 0//def DEBUG
    static bool show_call_stack = false;
    if (show_call_stack)
        OutputDebugStackTrace("----------------------------------------------------");
# endif // DEBUG
    profiler temp(m_id);
#endif // PROFILE_CRITICAL_SECTIONS
#if defined(XR_PLATFORM_POSIX)
	static_cast<std::recursive_mutex*>(pmutex)->lock();
#else
	EnterCriticalSection((CRITICAL_SECTION*)pmutex);
#endif
}

void xrCriticalSection::Leave()
{
#if defined(XR_PLATFORM_POSIX)
	static_cast<std::recursive_mutex*>(pmutex)->unlock();
#else
	LeaveCriticalSection((CRITICAL_SECTION*)pmutex);
#endif
}

BOOL xrCriticalSection::TryEnter()
{
#if defined(XR_PLATFORM_POSIX)
	return static_cast<std::recursive_mutex*>(pmutex)->try_lock();
#else
	return TryEnterCriticalSection((CRITICAL_SECTION*)pmutex);
#endif
}

xrCriticalSection::raii::raii(xrCriticalSection* critical_section)
	: critical_section(critical_section)
{
	VERIFY(critical_section);
	critical_section->Enter();
}

xrCriticalSection::raii::~raii()
{
	critical_section->Leave();
}

xrSRWLock::xrSRWLock()
{
#if !defined(XR_PLATFORM_POSIX)
    InitializeSRWLock(&smutex);
#endif
}

void xrSRWLock::AcquireExclusive()
{
	PROF_EVENT("xrSRWLock::AcquireExclusive");
#if defined(XR_PLATFORM_POSIX)
    smutex.lock();
#else
    AcquireSRWLockExclusive(&smutex);
#endif
}

void xrSRWLock::ReleaseExclusive()
{
	PROF_EVENT("xrSRWLock::ReleaseExclusive");
#if defined(XR_PLATFORM_POSIX)
    smutex.unlock();
#else
    ReleaseSRWLockExclusive(&smutex);
#endif
}

void xrSRWLock::AcquireShared()
{
	PROF_EVENT("xrSRWLock::AcquireShared");
#if defined(XR_PLATFORM_POSIX)
    smutex.lock_shared();
#else
    AcquireSRWLockShared(&smutex);
#endif
}

void xrSRWLock::ReleaseShared()
{
	PROF_EVENT("xrSRWLock::ReleaseShared");
#if defined(XR_PLATFORM_POSIX)
    smutex.unlock_shared();
#else
    ReleaseSRWLockShared(&smutex);
#endif
}

BOOL xrSRWLock::TryAcquireExclusive()
{
#if defined(XR_PLATFORM_POSIX)
    return smutex.try_lock();
#else
    return TryAcquireSRWLockExclusive(&smutex);
#endif
}

BOOL xrSRWLock::TryAcquireShared()
{
#if defined(XR_PLATFORM_POSIX)
    return smutex.try_lock_shared();
#else
    return TryAcquireSRWLockShared(&smutex);
#endif
}


xrSRWLockGuard::xrSRWLockGuard(xrSRWLock* lock, bool shared)
    : lock(lock), shared(shared)
{
    if (shared)
        lock->AcquireShared();
    else
        lock->AcquireExclusive();
}

xrSRWLockGuard::xrSRWLockGuard(xrSRWLock& lock, bool shared)
    : lock(&lock), shared(shared)
{
    if (shared)
        lock.AcquireShared();
    else
        lock.AcquireExclusive();
}

xrSRWLockGuard::~xrSRWLockGuard()
{
    if (shared)
        lock->ReleaseShared();
    else
        lock->ReleaseExclusive();
}
