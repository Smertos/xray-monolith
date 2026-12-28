////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_update_manager_inline.h
//	Created 	: 25.12.2002
//  Modified 	: 12.05.2004
//	Author		: Dmitriy Iassenev
//	Description : ALife Simulator update manager inline functions
////////////////////////////////////////////////////////////////////////////

#pragma once

#ifdef XR_MODULE_UNIT
} extern "C++" {
#endif
IC float CALifeUpdateManager::update_monster_factor() const
{
	return (m_update_monster_factor);
}
#ifdef XR_MODULE_UNIT
} export extern "C++" {
#endif
