#pragma once

#ifndef XR_MODULES
#include "Grenade.h"
#include "script_export_space.h"
#endif

class CF1 :
	public CGrenade
{
	typedef CGrenade inherited;
public:
	CF1(void);
	virtual ~CF1(void);

DECLARE_SCRIPT_REGISTER_FUNCTION
};
