#pragma once

#ifndef XR_MODULES
#include "Grenade.h"
#include "script_export_space.h"
#endif

class CRGD5 :
	public CGrenade
{
	typedef CGrenade inherited;
public:
	CRGD5(void);
	virtual ~CRGD5(void);

DECLARE_SCRIPT_REGISTER_FUNCTION
};
