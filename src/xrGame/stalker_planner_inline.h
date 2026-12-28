////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_planner_inline.h
//	Created 	: 26.03.2004
//  Modified 	: 26.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Stalker planner class inline functions
////////////////////////////////////////////////////////////////////////////

#pragma once

#ifdef XR_MODULE_UNIT
} extern "C++" {
#endif
IC void CStalkerPlanner::affect_cover(bool value)
{
	m_affect_cover = value;
}

IC bool CStalkerPlanner::affect_cover() const
{
	return (m_affect_cover);
}
#ifdef XR_MODULE_UNIT
} export extern "C++" {
#endif
