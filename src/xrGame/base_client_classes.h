////////////////////////////////////////////////////////////////////////////
//	Module 		: base_client_classes.h
//	Created 	: 20.12.2004
//  Modified 	: 20.12.2004
//	Author		: Dmitriy Iassenev
//	Description : XRay base client classes script export
////////////////////////////////////////////////////////////////////////////

#pragma once

#ifndef XR_MODULES
#include "script_export_space.h"
#endif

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
#ifdef XR_MODULE_UNIT
} extern "C++" {
#endif
template <>
void DLL_PureScript::script_register(lua_State* L);
#ifdef XR_MODULE_UNIT
} export extern "C++" {
#endif

typedef class_exporter<ISheduled> ISheduledScript;
#ifdef XR_MODULE_UNIT
} extern "C++" {
#endif
template <>
void ISheduledScript::script_register(lua_State* L);
#ifdef XR_MODULE_UNIT
} export extern "C++" {
#endif

typedef class_exporter<IRenderable> IRenderableScript;
#ifdef XR_MODULE_UNIT
} extern "C++" {
#endif
template <>
void IRenderableScript::script_register(lua_State* L);
#ifdef XR_MODULE_UNIT
} export extern "C++" {
#endif

typedef class_exporter<ICollidable> ICollidableScript;
#ifdef XR_MODULE_UNIT
} extern "C++" {
#endif
template <>
void ICollidableScript::script_register(lua_State* L);
#ifdef XR_MODULE_UNIT
} export extern "C++" {
#endif

typedef class_exporter<CObject> CObjectScript;
#ifdef XR_MODULE_UNIT
} extern "C++" {
#endif
template <>
void CObjectScript::script_register(lua_State* L);
#ifdef XR_MODULE_UNIT
} export extern "C++" {
#endif

typedef class_exporter<CBlend> CBlendScript;
#ifdef XR_MODULE_UNIT
} extern "C++" {
#endif
template <>
void CBlendScript::script_register(lua_State* L);
#ifdef XR_MODULE_UNIT
} export extern "C++" {
#endif

typedef class_exporter<IRenderVisual> IRender_VisualScript;
#ifdef XR_MODULE_UNIT
} extern "C++" {
#endif
template <>
void IRender_VisualScript::script_register(lua_State* L);
#ifdef XR_MODULE_UNIT
} export extern "C++" {
#endif

typedef class_exporter<IKinematicsAnimated> IKinematicsAnimatedScript;
#ifdef XR_MODULE_UNIT
} extern "C++" {
#endif
template <>
void IKinematicsAnimatedScript::script_register(lua_State* L);
#ifdef XR_MODULE_UNIT
} export extern "C++" {
#endif
