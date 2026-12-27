#ifndef dCylinder_h
#define dCylinder_h


#include "../../3rd party/ode/include/ode/common.h"

struct dxCylinder
{
	dReal radius, lz; // radius, length along y axis
};
extern int dCylinderClassUser;


dxGeom* dCreateCylinder(dSpaceID space, dReal r, dReal lz);
void dGeomCylinderSetParams(dGeomID g, dReal radius, dReal length);

void dGeomCylinderGetParams(dGeomID g, dReal* radius, dReal* length);
#endif //dCylinder_h
