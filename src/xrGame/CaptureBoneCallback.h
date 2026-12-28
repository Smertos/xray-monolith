#pragma once


#ifndef XR_MODULES
#include "../xrPhysics/PhysicsShell.h"
#endif

struct CPHCaptureBoneCallback :
	public NearestToPointCallback
{
	virtual bool operator()(u16 bid) = 0;

	virtual bool operator()(CPhysicsElement* e)
	{
		return (*this)(e->m_SelfID);
	};
};
