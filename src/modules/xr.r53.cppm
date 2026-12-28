module;
#include "xrModules.h"
export module xr.r53;
import std.compat;
export import xr.core;
export import xr.engine;
export import xr.engine5;
export import xr.r5.pure2;
export extern "C++"
{
#include "xrParticles/psystem.h"
#include "xrParticles/stdafx.h"
#include "Layers/xrRenderPC_R5/R5ParticleDefinitions.h"
#include "Layers/xrRenderPC_R5/R5Particles.h"
#include "xrParticles/particle_core.h"
#include "xrParticles/particle_actions.h"
#include "xrParticles/particle_actions_collection.h"
#include "Layers/xrRenderPC_R5/R5LightAdapters.h"
#include "Layers/xrRenderPC_R5/R5ModelPool.h"
#include "Layers/xrRenderPC_R5/R5ObjectSpecific.h"
#include "xrParticles/particle_effect.h"
#include "xrParticles/noise.h"
}
