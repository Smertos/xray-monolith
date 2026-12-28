///////////////////////////////////////////////////////////////
// GraviArtifact.h
// GraviArtefact - гравитационный артефакт, прыгает на месте
// и парит над землей
///////////////////////////////////////////////////////////////

#pragma once
#ifndef XR_MODULES
#include "Artefact.h"
#endif

class CGraviArtefact : public CArtefact
{
private:
	typedef CArtefact inherited;
public:
	CGraviArtefact(void);
	virtual ~CGraviArtefact(void);

	virtual void Load(LPCSTR section);

protected:
	virtual void UpdateCLChild();
	//параметры артефакта
	float m_fJumpHeight;
	float m_fEnergy;
};
