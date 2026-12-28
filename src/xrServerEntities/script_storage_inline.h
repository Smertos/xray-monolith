////////////////////////////////////////////////////////////////////////////
//	Module 		: script_storage_inline.h
//	Created 	: 01.04.2004
//  Modified 	: 01.04.2004
//	Author		: Dmitriy Iassenev
//	Description : XRay Script Storage inline functions
////////////////////////////////////////////////////////////////////////////

#pragma once

#ifdef XR_MODULE_UNIT
} extern "C++" {
#endif
IC lua_State* CScriptStorage::lua()
{
	return (m_virtual_machine);
}

IC void CScriptStorage::current_thread(CScriptThread* thread)
{
	VERIFY((thread && !m_current_thread) || !thread);
	m_current_thread = thread;
}

IC CScriptThread* CScriptStorage::current_thread() const
{
	return (m_current_thread);
}
#ifdef XR_MODULE_UNIT
} export extern "C++" {
#endif
