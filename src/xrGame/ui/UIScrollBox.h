#pragma once
#ifndef XR_MODULES
#include "UIFrameLineWnd.h"
#endif

class CUIScrollBox : public CUIFrameLineWnd
{
	typedef CUIFrameLineWnd inherited;
public:
	CUIScrollBox();

	virtual bool OnMouseAction(float x, float y, EUIMessages mouse_action);
};
