module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
export module xr.game.main.leaf2;
import std.compat;
export import xr.engine15;
export import xr.engine20;
export import xr.engine3;
export import xr.engine5;
export import xr.engine6;
export import xr.engine7;
export import xr.game.base10;
export import xr.game.base11;
export import xr.game.base17;
export import xr.game.base22;
export import xr.game.base26;
export import xr.game.base29;
export import xr.game.base36;
export import xr.game.base41;
import xr.core;
export extern "C++"
{
#include "xrGame/ui/ArtefactDetectorUI.h"
#include "xrGame/CustomDevice.h"
#include "xrGame/CustomDetector.h"
#include "xrGame/SimpleDetector.h"
#include "xrGame/EliteDetector.h"
#include "xrGame/AdvancedDetector.h"
#include "xrGame/Flashlight.h"
#include "xrGame/Dosimeter.h"
#include "xrGame/UIDosimeter.h"
#include "xrGame/ActorNightVision.h"
}
