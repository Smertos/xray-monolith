#pragma once

#ifndef XR_MODULES
#include "UIStatic.h"
#endif

class CUIStatic;

class CUIProgressShape : public CUIStatic
{
	friend class CUIXmlInit;
public:
	CUIProgressShape();
	virtual ~CUIProgressShape();
	void SetPos(int pos, int max);
	void SetPos(float pos);
	void SetTextVisible(bool b);

	virtual void Draw();

public:
	float m_stage;

protected:
	bool m_bClockwise;
	u32 m_sectorCount;
	bool m_bText;
	bool m_blend;

	float m_angle_begin;
	float m_angle_end;
};
