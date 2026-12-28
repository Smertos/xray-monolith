#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.engine24;
import xr.engine6;
import xr.game.base16;
import xr.game.base20;
import xr.game.base21;
import xr.game.base24;
import xr.game.common10;
import xr.game.common8;
import xr.game.main36;
#endif
#ifndef XR_MODULES
#include "StdAfx.h"
#include "ai_monster_utils.h"
#include "../../Entity.h"
#include "../../ai_object_location.h"
#include "../../ai_space.h"
#include "../../level_graph.h"
#include "../../../Include/xrRender/Kinematics.h"
#include "basemonster/base_monster.h"
#endif
// проверить, находится ли объект entity на ноде
// возвращает позицию объекта, если он находится на ноде, или центр его ноды
Fvector get_valid_position(const CEntity* entity, const Fvector& actual_position)
{
	if (
		ai().level_graph().valid_vertex_id(entity->ai_location().level_vertex_id()) &&
		ai().level_graph().valid_vertex_position(entity->Position()) &&
		ai().level_graph().inside(entity->ai_location().level_vertex_id(), entity->Position())
	)
		return (actual_position);
	else
		return (ai().level_graph().vertex_position(entity->ai_location().level_vertex()));
}

// возвращает true, если объект entity находится на ноде
bool object_position_valid(const CEntity* entity)
{
	return (
		ai().level_graph().valid_vertex_id(entity->ai_location().level_vertex_id()) &&
		ai().level_graph().valid_vertex_position(entity->Position()) &&
		ai().level_graph().inside(entity->ai_location().level_vertex_id(), entity->Position())
	);
}

Fvector get_bone_position(CObject* object, LPCSTR bone_name)
{
	u16 bone_id = smart_cast<IKinematics*>(object->Visual())->LL_BoneID(bone_name);
	CBoneInstance& bone = smart_cast<IKinematics*>(object->Visual())->LL_GetBoneInstance(bone_id);

	Fmatrix global_transform;
	global_transform.mul(object->XFORM(), bone.mTransform);

	return (global_transform.c);
}

Fvector get_head_position(CObject* object)
{
	pcstr bone_name = "bip01_head";
	if (CBaseMonster* monster = smart_cast<CBaseMonster*>(object))
	{
		bone_name = monster->get_head_bone_name();
	}

	return get_bone_position(object, bone_name);
}
