///////////////////////////////////////////////////////////////
// ThornArtifact.h
// ThornArtefact - артефакт колючка
///////////////////////////////////////////////////////////////

#pragma once
#ifndef XR_MODULES
#include "Artefact.h"
#endif

class CThornArtefact : public CArtefact
{
private:
	typedef CArtefact inherited;
public:
	CThornArtefact(void);
	virtual ~CThornArtefact(void);

	virtual void Load(LPCSTR section);

protected:
};
