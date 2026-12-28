#pragma once

#ifndef XR_MODULES
#include "UIScrollView.h"
#include "UIStatsPlayerList.h"
#endif

class CUIXml;
class CUIFrameWindow;

class CUIStats : public CUIScrollView
{
public:
	CUIStats();
	virtual ~CUIStats();
	CUIWindow* InitStats(CUIXml& xml_doc, LPCSTR path, int team);
};
