////////////////////////////////////////////////////////////////////////////
//	Module 		: base_client_classes.h
//	Created 	: 20.12.2004
//  Modified 	: 20.12.2004
//	Author		: Dmitriy Iassenev
//	Description : XRay base client classes script export
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "script_export_space.h"

class DLL_Pure;
class ISpatial;
class ISheduled;
class IRenderable;
class ICollidable;
class CObject;
class IRenderVisual;
class FHierrarhyVisual;
class CBlend;
class IKinematics;
class IKinematicsAnimated;

typedef class_exporter<DLL_Pure> DLL_PureScript;
template <>
void DLL_PureScript::script_register(lua_State* L);

typedef class_exporter<ISheduled> ISheduledScript;
template <>
void ISheduledScript::script_register(lua_State* L);

typedef class_exporter<IRenderable> IRenderableScript;
template <>
void IRenderableScript::script_register(lua_State* L);

typedef class_exporter<ICollidable> ICollidableScript;
template <>
void ICollidableScript::script_register(lua_State* L);

typedef class_exporter<CObject> CObjectScript;
template <>
void CObjectScript::script_register(lua_State* L);

typedef class_exporter<CBlend> CBlendScript;
template <>
void CBlendScript::script_register(lua_State* L);

typedef class_exporter<IRenderVisual> IRender_VisualScript;
template <>
void IRender_VisualScript::script_register(lua_State* L);

typedef class_exporter<IKinematicsAnimated> IKinematicsAnimatedScript;
template <>
void IKinematicsAnimatedScript::script_register(lua_State* L);
