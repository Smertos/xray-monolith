#pragma once

#ifndef XR_MODULES
#include "script_object.h"
#endif

class CFryupZone : public CScriptObject
{
	typedef CScriptObject inherited;

public:
	CFryupZone();
	virtual ~CFryupZone();

#ifdef DEBUG
	virtual void	OnRender				( );
#endif
};
