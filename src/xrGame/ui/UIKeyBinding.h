#pragma once
#ifndef XR_MODULES
#include "UIWindow.h"
#endif
//#include "UIListWnd.h"
#ifndef XR_MODULES
#include "UIFrameWindow.h"
#include "UIFrameLineWnd.h"
#include "UIEditBox.h"
#endif

class CUIXml;
class CUIScrollView;

class CUIKeyBinding : public CUIWindow
{
public:
	CUIKeyBinding();
	void InitFromXml(CUIXml& xml_doc, LPCSTR path);
#ifdef DEBUG
	void			CheckStructure			(CUIXml& xml_doc);
	bool			IsActionExist			(LPCSTR action, CUIXml& xml_doc);
#endif
protected:
	void FillUpList(CUIXml& xml_doc, LPCSTR path);

	CUIFrameLineWnd m_header[3];
	CUIFrameWindow m_frame;
	CUIScrollView* m_scroll_wnd;
};
