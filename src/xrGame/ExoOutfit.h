///////////////////////////////////////////////////////////////
// ExoOutfit.h
// ExoOutfit - защитный костюм с усилением
///////////////////////////////////////////////////////////////


#pragma once

#ifndef XR_MODULES
#include "CustomOutfit.h"
#endif

class CExoOutfit : public CCustomOutfit
{
private:
	typedef CCustomOutfit inherited;
public:
	CExoOutfit(void);
	virtual ~CExoOutfit(void);
};
