#pragma once

#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0501
#endif // _WIN32_WINNT

#define WIN32_LEAN_AND_MEAN

#if defined(_WIN32) && !defined(XRAY_PORTABLE_WINDOWS)
#include <windows.h>
#include <intrin.h>
#else
#include <xmmintrin.h>
#endif
#include <stdio.h>

#pragma warning(disable:4995)
#pragma warning(default:4995)

#define ENGINE_API
#define ECORE_API

#include "../xrCore/xrCore.h"
#include "../Layers/xrRender/SkeletonXVertRender.h"
#include "../xrEngine/bone.h"
#define RENDER 1
#include "../xrEngine/Render.h"
#include "../xrEngine/device.h"
#include "../Layers/xrRender/light.h"

#include "xrCPU_Pipe.h"
#include "ttapi.h"
