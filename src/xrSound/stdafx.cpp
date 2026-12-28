// stdafx.cpp : source file that includes just the standard includes
// xrSound.pch will be the pre-compiled header
// stdafx.obj will contain the pre-compiled type information
#ifdef XR_MODULES
#include <AL/al.h>
#include <AL/alc.h>
#include <AL/efx.h>
#include <vorbis/codec.h>
#include <vorbis/vorbisfile.h>
#include "xrModules.h"
import std.compat;
import xr.core;
import xr.game.server4;
#endif

#ifndef XR_MODULES
#include "stdafx.h"
#endif

// TODO: reference any additional headers you need in STDAFX.H
// and not in this file

#	pragma comment(lib,	"xrCore.lib"		)
#	pragma comment(lib,	"xrCDB.lib"			)
