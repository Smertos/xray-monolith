#ifndef D_TRI_COLLIDER_COMMON
#define D_TRI_COLLIDER_COMMON


//#include "../ode_include.h"
#ifndef XR_MODULES
#include "../../3rd party/ode/include/ode/common.h"
#include "../ExtendedGeom.h"
#endif
#if !defined(XR_MODULES) || defined(XR_MODULE_UNIT)
#include "dTriColliderMath.h"
#endif


extern xr_vector<flags8> gl_cl_tries_state;

//extern xr_vector<int>::iterator		I,E,B				;


#define CONTACT(Ptr, Stride) ((dContactGeom*) (((char*)Ptr) + (Stride)))
//#define SURFACE(Ptr, Stride) ((dSurfaceParameters*) (((char*)Ptr) + (Stride-sizeof(dSurfaceParameters))))
#define SURFACE(Ptr, Stride) ((dSurfaceParameters*) (((char*)Ptr) + (Stride - offsetof(dContact, geom) + offsetof(dContact, surface))))
#define NUMC_MASK (0xffff)

#define M_SIN_PI_3		REAL(0.8660254037844386467637231707529362)
#define M_COS_PI_3		REAL(0.5000000000000000000000000000000000)
#endif
