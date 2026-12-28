// stdafx.h : include file for standard system include files,
// or project specific include files that are used frequently, but
// are changed infrequently
//
#ifndef stdafxH
#define stdafxH
#pragma once

#ifndef XR_MODULES
#include "../xrCore/xrCore.h"
#endif

// mmsystem.h
#if defined(_WIN32) && !defined(XRAY_PORTABLE_WINDOWS)
#define MMNOSOUND
#define MMNOMIDI
#define MMNOAUX
#define MMNOMIXER
#define MMNOJOY
#include <mmsystem.h>

// mmreg.h
#define NOMMIDS
#define NONEWRIFF
#define NOJPEGDIB
#define NONEWIC
#define NOBITMAP
#include <mmreg.h>
#endif

#include <vorbis/codec.h>
#include <vorbis/vorbisfile.h>

#ifndef XR_MODULES
#include "../xrCDB/xrCDB.h"
#include "Sound.h"
#endif

#define ENGINE_API

#ifndef XR_MODULES
#include "../xrCore/xr_resource.h"
#endif
#include "../xrCore/profiler.h"

#endif
