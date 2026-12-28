////////////////////////////////////////////////////////////////////////////
//	Module 		: script_binder_inline.h
//	Created 	: 26.03.2004
//  Modified 	: 26.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Script objects binder inline functions
////////////////////////////////////////////////////////////////////////////

#pragma once

#ifdef XR_MODULE_UNIT
} extern "C++" {
#endif
IC CScriptBinderObject* CScriptBinder::object()
{
	return (m_object);
}
#ifdef XR_MODULE_UNIT
} export extern "C++" {
#endif
