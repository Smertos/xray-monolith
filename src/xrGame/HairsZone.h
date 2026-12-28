#pragma once

#ifndef XR_MODULES
#include "CustomZone.h"
#endif
//#include "../Include/xrRender/KinematicsAnimated.h"
#ifndef XR_MODULES
#include "../Include/xrRender/KinematicsAnimated.h"
#endif
#include "ZoneVisual.h"

#ifndef XR_MODULES
#include "script_export_space.h"
#endif

class CHairsZone : public CVisualZone
{
	typedef CVisualZone inherited;
public:
	virtual void Affect(SZoneObjectInfo* O);
	virtual void Load(LPCSTR section);

protected:
	float m_min_speed_to_react;
	virtual bool BlowoutState();
	virtual void CheckForAwaking();

DECLARE_SCRIPT_REGISTER_FUNCTION
};
