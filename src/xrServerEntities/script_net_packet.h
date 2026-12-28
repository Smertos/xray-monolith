////////////////////////////////////////////////////////////////////////////
//	Module 		: script_net packet.h
//	Created 	: 06.02.2004
//  Modified 	: 24.06.2004
//	Author		: Dmitriy Iassenev
//	Description : XRay Script net packet class
////////////////////////////////////////////////////////////////////////////

#pragma once

#ifndef XR_MODULES
#include "script_export_space.h"
#endif
class NET_Packet;

typedef class_exporter<NET_Packet> CScriptNetPacket;

#ifdef XR_MODULE_UNIT
} extern "C++" {
#endif
template <>
void CScriptNetPacket::script_register(lua_State* L);
#ifdef XR_MODULE_UNIT
} export extern "C++" {
#endif
