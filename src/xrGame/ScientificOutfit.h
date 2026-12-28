///////////////////////////////////////////////////////////////
// ScientificOutfit.h
// ScientificOutfit - защитный костюм ученого
///////////////////////////////////////////////////////////////


#pragma once

#ifndef XR_MODULES
#include "CustomOutfit.h"
#endif

class CScientificOutfit : public CCustomOutfit
{
private:
	typedef CCustomOutfit inherited;
public:
	CScientificOutfit(void);
	virtual ~CScientificOutfit(void);
};
