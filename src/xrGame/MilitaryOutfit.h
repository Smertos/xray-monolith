///////////////////////////////////////////////////////////////
// MilitaryOutfit.h
// MilitaryOutfit - защитный костюм военного
///////////////////////////////////////////////////////////////


#pragma once

#ifndef XR_MODULES
#include "CustomOutfit.h"
#endif

class CMilitaryOutfit : public CCustomOutfit
{
private:
	typedef CCustomOutfit inherited;
public:
	CMilitaryOutfit(void);
	virtual ~CMilitaryOutfit(void);
};
