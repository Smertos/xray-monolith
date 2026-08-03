#ifndef IRenderDetailModelH
#define IRenderDetailModelH
#pragma once

#include "../../Include/xrRender/RenderDetailModel.h"

//////////////////////////////////////////////////////////////////////////
// definition (Detail Model)
class IRender_DetailModel
{
public:
	struct fvfVertexIn
	{
		Fvector P;
		float u, v;
	};

	struct fvfVertexOut
	{
		Fvector P;
		u32 C;
		float u, v;
	};

public:
	Fsphere bv_sphere;
	Fbox bv_bb;
	flags32 m_Flags;
	float m_fMinScale;
	float m_fMaxScale;

	// The detail archive stores the recipe and texture identities next to the
	// geometry. R5 consumes those identities directly instead of constructing a
	// legacy renderer shader object.
	shared_str shader_name;
	shared_str texture_name;
#ifndef XRAY_R5_V1
	ref_shader shader;
#endif
	fvfVertexIn* vertices;
	u32 number_vertices;
	u16* indices;
	u32 number_indices;
public:
	virtual void transfer(Fmatrix& mXform, fvfVertexOut* vDest, u32 C, u16* iDest, u32 iOffset) = 0;
	virtual void transfer(Fmatrix& mXform, fvfVertexOut* vDest, u32 C, u16* iDest, u32 iOffset, float du, float dv) = 0;

	virtual ~IRender_DetailModel()
	{
	};
};

#endif
