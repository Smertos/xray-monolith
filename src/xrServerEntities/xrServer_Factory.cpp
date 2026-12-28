////////////////////////////////////////////////////////////////////////////
//	Module 		: xrServer_Factory.cpp
//	Created 	: 19.09.2002
//  Modified 	: 04.06.2003
//	Author		: Oles Shyshkovtsov, Alexander Maksimchuk, Victor Reutskiy and Dmitriy Iassenev
//	Description : Server objects factory
////////////////////////////////////////////////////////////////////////////
#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.base17;
import xr.game.base21;
import xr.game.server2;
import xr.third.lua;
#endif

#ifndef XR_MODULES
#include "StdAfx.h"
#include "object_factory.h"
#include "xrServer_Objects.h"
#include "xrServer_Objects_ALife_Monsters.h"

#include <luabind/wrapper_base.hpp>
#endif

#include <deque>

CSE_Abstract* F_entity_Create(LPCSTR section)
{
	if (!pSettings->section_exist(section)) return nullptr;
	return (object_factory().server_object(pSettings->r_clsid(section, "class"), section));
}

// Scripts keep server objects and call them after the engine has released them.
// The stock xr_motivator.script does so with squads. The heap of the MSVC builds
// leaves most of a freed object unchanged, so there such a call returns the last
// values. Other heaps overwrite the first bytes, which hold the virtual table.
#if defined(_MSC_VER)
void release_server_object(CSE_Abstract* object)
{
	xr_delete(object);
}

void update_released_server_objects()
{
}

void delete_released_server_objects()
{
}

void close_lua(lua_State* L)
{
	lua_close(L);
}
#else
#if defined(__SANITIZE_ADDRESS__)
#	define SERVER_OBJECTS_SANITIZED
#elif defined(__has_feature)
#	if __has_feature(address_sanitizer)
#		define SERVER_OBJECTS_SANITIZED
#	endif
#endif

namespace
{
// Objects of plain C++ classes. Nobody knows whether a script refers to them, so
// the last ones simply stay.
std::deque<CSE_Abstract*> released_objects;
#ifdef SERVER_OBJECTS_SANITIZED
constexpr size_t max_released_objects = 0;
#else
constexpr size_t max_released_objects = 1024;
#endif

// Objects of script classes that Lua owns again, by the address that Lua knows.
xr_map<void*, CSE_Abstract*> lua_objects;
// Those that Lua has collected
xr_vector<CSE_Abstract*> collected_objects;
bool lua_closes = false;

// Guards the three lists. While the main thread renders, the second one updates
// ALife, where scripts release objects, and collects the garbage of Lua.
xrCriticalSection released_objects_lock;

bool keep_released_objects()
{
	// For tools that look for engine code with the same mistake
	static const bool keep = !strstr(Core.Params, "-strict_server_objects");
	return keep;
}

// Any thread collects garbage, also in the middle of an update of the object. So
// the object waits for the main thread, unless this is the end of Lua, which the
// object refers to.
void on_collected_by_lua(void* address)
{
	CSE_Abstract* object;
	{
		xrCriticalSectionGuard guard(released_objects_lock);
		const auto entry = lua_objects.find(address);
		object = entry->second;
		lua_objects.erase(entry);
		if (!lua_closes)
		{
			collected_objects.push_back(object);
			return;
		}
	}
	xr_delete(object);
}

void delete_released_objects(size_t kept)
{
	xr_vector<CSE_Abstract*> objects;
	{
		xrCriticalSectionGuard guard(released_objects_lock);
		objects.swap(collected_objects);
		while (released_objects.size() > kept)
		{
			objects.push_back(released_objects.front());
			released_objects.pop_front();
		}
	}
	for (CSE_Abstract* object : objects)
		xr_delete(object);
}
}

void release_server_object(CSE_Abstract* object)
{
	if (!keep_released_objects())
	{
		xr_delete(object);
		return;
	}

	if (object->m_released) return;

	// The members of a squad go back to the game now, not when the squad is deleted.
	if (auto group = smart_cast<CSE_ALifeOnlineOfflineGroup*>(object))
		group->unregister_members();
	object->m_released = true;

	auto script_object = dynamic_cast<::luabind::wrap_base*>(object);
	xrCriticalSectionGuard guard(released_objects_lock);
	if (!script_object)
		released_objects.push_back(object);
	// Script classes: Lua has created the object, and now decides when it ends.
	// Without an address, the engine has never owned the object.
	else if (void* address = ::luabind::return_to_lua(*script_object, &on_collected_by_lua))
		lua_objects.emplace(address, object);
}

void update_released_server_objects()
{
	delete_released_objects(max_released_objects);
}

void delete_released_server_objects()
{
	delete_released_objects(0);
}

void close_lua(lua_State* L)
{
	// First, because the destructors below may start a collection.
	lua_closes = true;
	delete_released_server_objects();
	lua_close(L);
	lua_closes = false;
}
#endif
