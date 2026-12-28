////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_surge_manager_inline.h
//	Created 	: 25.12.2002
//  Modified 	: 12.05.2004
//	Author		: Dmitriy Iassenev
//	Description : ALife Simulator surge manager inline functions
////////////////////////////////////////////////////////////////////////////

#pragma once

#ifdef XR_MODULE_UNIT
} extern "C++" {
#endif
IC CALifeSurgeManager::CALifeSurgeManager(xrServer* server, LPCSTR section) :
	inherited(server, section)
{
}
#ifdef XR_MODULE_UNIT
} export extern "C++" {
#endif
