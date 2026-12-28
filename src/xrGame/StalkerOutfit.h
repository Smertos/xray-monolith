///////////////////////////////////////////////////////////////
// StalkerOutfit.cpp
// StalkerOutfit - защитный костюм сталкера
///////////////////////////////////////////////////////////////


#pragma once

#ifndef XR_MODULES
#include "CustomOutfit.h"
#include "script_export_space.h"
#endif

class CStalkerOutfit : public CCustomOutfit
{
private:
	typedef CCustomOutfit inherited;
public:
	CStalkerOutfit(void);
	virtual ~CStalkerOutfit(void);

DECLARE_SCRIPT_REGISTER_FUNCTION
};
