////////////////////////////////////////////////////////////////////////////
//	Module 		: xrServer_Factory.cpp
//	Created 	: 19.09.2002
//  Modified 	: 04.06.2003
//	Author		: Oles Shyshkovtsov, Alexander Maksimchuk, Victor Reutskiy and Dmitriy Iassenev
//	Description : Server objects factory
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "object_factory.h"
#include "xrServer_Objects.h"
#include "xrServer_Objects_ALife_Monsters.h"

#include <luabind/wrapper_base.hpp>

#include <deque>
#include <thread>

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

void delete_released_server_objects()
{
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
// the last ones simply stay. Only the main thread releases objects.
std::deque<CSE_Abstract*> released_objects;
constexpr size_t max_released_objects = 1024;

// Objects of script classes that Lua owns again, by the address that Lua knows.
xr_map<void*, CSE_Abstract*> lua_objects;
// Those that Lua has collected on another thread
xr_vector<CSE_Abstract*> collected_objects;
// Guards lua_objects and collected_objects
xrCriticalSection lua_objects_lock;
std::thread::id main_thread;

bool keep_released_objects()
{
	// For tools that look for engine code with the same mistake
	static const bool keep = !strstr(Core.Params, "-strict_server_objects");
	return keep;
}

void delete_oldest_object()
{
	CSE_Abstract* object = released_objects.front();
	released_objects.pop_front();
	xr_delete(object);
}

// Lua collects garbage on the second thread while the main thread renders. The
// destructors must not run there: the counters of shared_str are not atomic.
void on_collected_by_lua(void* address)
{
	CSE_Abstract* object;
	{
		xrCriticalSectionGuard guard(lua_objects_lock);
		const auto entry = lua_objects.find(address);
		object = entry->second;
		lua_objects.erase(entry);
		if (std::this_thread::get_id() != main_thread)
		{
			collected_objects.push_back(object);
			return;
		}
	}
	xr_delete(object);
}

void delete_collected_objects()
{
	xr_vector<CSE_Abstract*> objects;
	{
		xrCriticalSectionGuard guard(lua_objects_lock);
		objects.swap(collected_objects);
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

	main_thread = std::this_thread::get_id();
	delete_collected_objects();

	// The members of a squad go back to the game now, not when the squad is deleted.
	if (auto group = smart_cast<CSE_ALifeOnlineOfflineGroup*>(object))
		group->unregister_members();
	object->m_released = true;

	// Script classes: Lua has created the object, and now decides when it ends.
	if (auto script_object = dynamic_cast<::luabind::wrap_base*>(object))
	{
		// Without an address, the engine has never owned the object.
		if (void* address = ::luabind::return_to_lua(*script_object, &on_collected_by_lua))
		{
			xrCriticalSectionGuard guard(lua_objects_lock);
			lua_objects.emplace(address, object);
		}
		return;
	}

#ifdef SERVER_OBJECTS_SANITIZED
	xr_delete(object);
#else
	released_objects.push_back(object);
	if (released_objects.size() > max_released_objects)
		delete_oldest_object();
#endif
}

void delete_released_server_objects()
{
	delete_collected_objects();
	while (!released_objects.empty())
		delete_oldest_object();
}
#endif
