module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
export module xr.game.base30;
import std.compat;
export import xr.cdb;
export import xr.engine15;
export import xr.engine19;
export import xr.engine20;
export import xr.engine3;
export import xr.engine5;
export import xr.engine6;
export import xr.engine7;
export import xr.game.base15;
export import xr.game.base2;
export import xr.game.base25;
export import xr.game.base26;
export import xr.game.base28;
export import xr.game.base29;
export import xr.game.base3;
export import xr.game.base4;
export import xr.game.base5;
import xr.core;
export extern "C++"
{
#include "xrGame/actor_defs.h"
#include "xrGame/player_hud_legs.h"
#include "xrGame/ph_shell_interface.h"
#include "xrGame/PHShellCreator.h"
#include "xrGame/physic_item.h"
#include "xrGame/CarLights.h"
#include "xrGame/holder_custom.h"
#include "xrGame/PHCollisionDamageReceiver.h"
#include "xrGame/CarDamageParticles.h"
#include "xrGame/Explosive.h"
#include "xrGame/ShootingObject.h"
#include "xrGame/RocketLauncher.h"
#include "xrGame/object_manager.h"
#include "xrGame/object_manager_inline.h"
#include "xrGame/firedeps.h"
#include "xrGame/CameraRecoil.h"
#include "xrGame/NewZoomFlag.h"
#include "xrGame/player_hud.h"
#include "xrGame/ai/stalker/ai_stalker_space.h"
#include "xrGame/script_sound.h"
#include "xrGame/physic_item_inline.h"
}
