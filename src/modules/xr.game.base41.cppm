module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
export module xr.game.base41;
import std.compat;
export import xr.cdb;
export import xr.cdb2;
export import xr.core;
export import xr.engine.pure;
export import xr.engine12;
export import xr.engine13;
export import xr.engine15;
export import xr.engine16;
export import xr.engine19;
export import xr.engine2;
export import xr.engine20;
export import xr.engine3;
export import xr.engine5;
export import xr.engine6;
export import xr.engine7;
export import xr.engine8;
export import xr.game.base10;
export import xr.game.base13;
export import xr.game.base14;
export import xr.game.base15;
export import xr.game.base17;
export import xr.game.base19;
export import xr.game.base2;
export import xr.game.base21;
export import xr.game.base22;
export import xr.game.base23;
export import xr.game.base24;
export import xr.game.base25;
export import xr.game.base26;
export import xr.game.base27;
export import xr.game.base28;
export import xr.game.base29;
export import xr.game.base3;
export import xr.game.base30;
export import xr.game.base31;
export import xr.game.base32;
export import xr.game.base33;
export import xr.game.base34;
export import xr.game.base35;
export import xr.game.base36;
export import xr.game.base37;
export import xr.game.base38;
export import xr.game.base39;
export import xr.game.base4;
export import xr.game.base40;
export import xr.game.base5;
export import xr.game.base6;
export import xr.game.base7;
export import xr.game.base8;
export import xr.game.common2;
export import xr.game.main;
export import xr.physics2;
export import xr.physics3;
import xr.third.lua;
export extern "C++"
{
#include "xrGame/HUDManager.h"
#include "xrGame/inventory_item_object.h"
#include "xrGame/WeaponAmmo.h"
#include "xrGame/Car.h"
#include "xrGame/memory_manager_inline.h"
#include "xrGame/helicopter.h"
#include "xrGame/CustomOutfit.h"
#include "xrGame/ActorHelmet.h"
#include "xrGame/HudItem.h"
#include "xrGame/hud_item_object.h"
#include "xrGame/Artefact.h"
#include "xrGame/game_cl_base.h"
#include "xrGame/game_cl_single.h"
#include "xrGame/Weapon.h"
#include "xrGame/WeaponMagazined.h"
#include "xrGame/WeaponMagazinedWGrenade.h"
#include "xrGame/eatable_item_object.h"
#include "xrGame/FoodItem.h"
#include "xrGame/medkit.h"
#include "xrGame/antirad.h"
#include "xrGame/BottleItem.h"
#include "xrGame/Missile.h"
#include "xrGame/WeaponCustomPistol.h"
#include "xrGame/WeaponKnife.h"
#include "xrGame/searchlight.h"
#include "xrGame/script_game_object.h"
#include "xrGame/script_attachment_manager.h"
#include "xrGame/WeaponStatMgun.h"
#include "xrGame/Actor.h"
#include "xrGame/script_sound_inline.h"
#include "xrGame/ai/stalker/ai_stalker.h"
#include "xrGame/script_movement_action_inline.h"
#include "xrGame/script_watch_action_inline.h"
#include "xrGame/script_sound_action.h"
#include "xrGame/script_sound_action_inline.h"
#include "xrGame/script_object_action_inline.h"
#include "xrGame/script_monster_action_inline.h"
#include "xrGame/script_entity_action.h"
#include "xrGame/Grenade.h"
#include "xrGame/inventory_item_object_inline.h"
}

#ifdef XR_COMMON_TEMPLATES
extern "C++"
{
template class std::vector<CCartridge, xalloc<CCartridge>>;
}
#endif
