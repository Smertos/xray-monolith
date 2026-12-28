///////////////////////////////////////////////////////////////
// ZudaArtifact.h
// ZudaArtefact - артефакт зуда
///////////////////////////////////////////////////////////////

#pragma once
#ifndef XR_MODULES
#include "Artefact.h"
#endif

class CZudaArtefact : public CArtefact
{
private:
	typedef CArtefact inherited;
public:
	CZudaArtefact(void);
	virtual ~CZudaArtefact(void);

	virtual void Load(LPCSTR section);

protected:
};
