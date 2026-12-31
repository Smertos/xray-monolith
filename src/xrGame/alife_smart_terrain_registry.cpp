////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_smart_terrain_registry.cpp
//	Created 	: 20.09.2005
//  Modified 	: 20.09.2005
//	Author		: Dmitriy Iassenev
//	Description : ALife smart terrain registry
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "alife_smart_terrain_registry.h"
#include "xrServer_Objects_ALife_Monsters.h"
#include "pch_script.h"

CALifeSmartTerrainRegistry::~CALifeSmartTerrainRegistry()
{
}

void CALifeSmartTerrainRegistry::add(CSE_ALifeDynamicObject* object)
{
	CSE_ALifeSmartZone* zone = smart_cast<CSE_ALifeSmartZone*>(object);
	if (!zone)
		return;

	OBJECTS::const_iterator I = objects().find(object->ID);
	VERIFY(I == objects().end());
	m_objects.insert(std::make_pair(object->ID, zone));

	// Scripts look for a terrain by comparing the numbers of all, hundreds of times per frame.
	// The number does not change until remove().
	if (const auto script = dynamic_cast<const ::luabind::wrap_base*>(zone))
		script->store_member("id", object->ID);
}

void CALifeSmartTerrainRegistry::remove(CSE_ALifeDynamicObject* object)
{
	CSE_ALifeSmartZone* zone = smart_cast<CSE_ALifeSmartZone*>(object);
	if (!zone)
		return;

	OBJECTS::iterator I = m_objects.find(object->ID);
	VERIFY(I != m_objects.end());
	m_objects.erase(I);

	if (const auto script = dynamic_cast<const ::luabind::wrap_base*>(zone))
		script->drop_member("id", object->ID);
}
