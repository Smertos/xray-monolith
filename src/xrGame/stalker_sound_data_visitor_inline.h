////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_sound_data_visitor_inline.h
//	Created 	: 02.02.2005
//  Modified 	: 02.02.2005
//	Author		: Dmitriy Iassenev
//	Description : Stalker sound data visitor inline functions
////////////////////////////////////////////////////////////////////////////

#pragma once

#ifdef XR_MODULE_UNIT
} extern "C++" {
#endif
IC CStalkerSoundDataVisitor::CStalkerSoundDataVisitor(CAI_Stalker* object)
{
	VERIFY(object);
	m_object = object;
}

IC CAI_Stalker& CStalkerSoundDataVisitor::object() const
{
	VERIFY(m_object);
	return (*m_object);
}
#ifdef XR_MODULE_UNIT
} export extern "C++" {
#endif
