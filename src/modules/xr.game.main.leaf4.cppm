module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
export module xr.game.main.leaf4;
import std.compat;
export import xr.engine15;
export import xr.engine20;
export import xr.engine24;
export import xr.engine3;
export import xr.engine5;
export import xr.game.base2;
export import xr.game.base24;
export import xr.game.base25;
export import xr.game.base26;
export import xr.game.base3;
export import xr.game.base41;
export import xr.physics2;
import xr.core;
export extern "C++"
{
#include "xrGame/BlackDrops.h"
#include "xrGame/GraviArtifact.h"
#include "xrGame/BlackGraviArtifact.h"
#include "xrGame/BastArtifact.h"
#include "xrGame/ThornArtifact.h"
#include "xrGame/RustyHairArtifact.h"
#include "xrGame/Bolt.h"
#include "xrGame/InfoDocument.h"
#include "xrGame/BreakableObject.h"
#include "xrGame/Needles.h"
#include "xrGame/CaptureBoneCallback.h"
}
