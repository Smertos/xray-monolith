module;
#include "xrModules.h"
export module xr.engine4;
import std.compat;
export import xr.cdb;
export import xr.core;
export import xr.engine.pure;
export import xr.engine2;
export import xr.engine3;
export import xr.engine5;
export extern "C++"
{
#include "Include/xrRender/LensFlareRender.h"
#include "Include/xrRender/RainRender.h"
#include "Include/xrRender/ThunderboltDescRender.h"
#include "xrEngine/thunderbolt.h"
#include "Include/xrRender/ThunderboltRender.h"
#include "xrEngine/xr_efflensflare.h"
#include "Include/xrRender/UISequenceVideoItem.h"
#include "Include/xrRender/DebugRender.h"
#include "xrGame/debug_renderer.h"
#include "xrGame/debug_renderer_inline.h"
#include "Layers/xrRenderPC_R5/R5ControlledRenderable.h"
#include "Include/xrRender/ParticleCustom.h"
}
