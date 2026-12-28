module;
#include "xrModules.h"
export module xr.engine7;
import std.compat;
export import xr.engine6;
import xr.core;
export extern "C++"
{
#include "xrEngine/SkeletonMotionDefs.h"
#include "xrEngine/SkeletonMotions.h"
#include "Include/xrRender/animation_motion.h"
#include "Include/xrRender/animation_blend.h"
#include "Layers/xrRender/KinematicAnimatedDefs.h"
#include "Include/xrRender/KinematicsAnimated.h"
}
