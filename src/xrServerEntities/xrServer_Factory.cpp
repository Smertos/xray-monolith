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

CSE_Abstract* F_entity_Create(LPCSTR section)
{
	if (!pSettings->section_exist(section)) return nullptr;
	return (object_factory().server_object(pSettings->r_clsid(section, "class"), section));
}

// Scripts keep server objects and call them after the engine has released them.
// The stock xr_motivator.script does so with squads. On Windows such a call
// reads freed but unchanged memory and returns the last values. Other systems
// reuse the first bytes at once, which hold the virtual table.
#if defined(_WIN32)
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
}

void release_server_object(CSE_Abstract* object)
{
	if (!keep_released_objects())
	{
		xr_delete(object);
		return;
	}

	// The members of a squad go back to the game now, not when the squad is deleted.
	if (auto group = smart_cast<CSE_ALifeOnlineOfflineGroup*>(object))
		group->unregister_members();
	object->m_released = true;

	// Script classes: Lua has created the object, and now decides when it ends.
	if (auto script_object = dynamic_cast<::luabind::wrap_base*>(object))
	{
		if (!::luabind::return_to_lua(*script_object))
			xr_delete(object);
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
	while (!released_objects.empty())
		delete_oldest_object();
}
#endif
