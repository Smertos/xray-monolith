///////////////////////////////////////////////////////////////
// BlackDrops.h
// BlackDrops - черные капли
///////////////////////////////////////////////////////////////

#pragma once
#ifndef XR_MODULES
#include "Artefact.h"
#endif

class CBlackDrops : public CArtefact
{
private:
	typedef CArtefact inherited;
public:
	CBlackDrops(void);
	virtual ~CBlackDrops(void);

	virtual void Load(LPCSTR section);

protected:
};
