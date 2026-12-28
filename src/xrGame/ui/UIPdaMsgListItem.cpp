#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.common6;
import xr.game.ui.leaf10;
import xr.xmlparser;
#endif
#ifndef XR_MODULES
#include "StdAfx.h"
#include "UIPdaMsgListItem.h"
#include "xrUIXmlParser.h"
#include "UIXmlInit.h"
#endif

CUIPdaMsgListItem::~CUIPdaMsgListItem() {
	if (news) {
		xr_delete(news);
	}
}

void CUIPdaMsgListItem::SetFont(CGameFont* pFont)
{
	UITimeText.SetFont(pFont);
	UICaptionText.SetFont(pFont);
	UIMsgText.SetFont(pFont);
}

GAME_NEWS_DATA* CUIPdaMsgListItem::addNews(GAME_NEWS_DATA* fromNews)
{
	if (news) {
		xr_delete(news);
	}
	news = xr_new<GAME_NEWS_DATA>(*fromNews);
	return news;
}

GAME_NEWS_DATA* CUIPdaMsgListItem::getNews()
{
	return news;
}

void CUIPdaMsgListItem::InitPdaMsgListItem(const Fvector2& size)
{
	inherited::SetWndSize(size);

	CUIXml uiXml;
	uiXml.Load(CONFIG_PATH, UI_PATH, "maingame_pda_msg.xml");

	CUIXmlInit xml_init;
	AttachChild(&UIIcon);
	xml_init.InitStatic(uiXml, "icon_static", 0, &UIIcon);
	UIIcon.SetCoverTexture(true);

	AttachChild(&UITimeText);
	xml_init.InitTextWnd(uiXml, "time_static", 0, &UITimeText);

	AttachChild(&UICaptionText);
	xml_init.InitTextWnd(uiXml, "caption_static", 0, &UICaptionText);

	AttachChild(&UIMsgText);
	xml_init.InitTextWnd(uiXml, "msg_static", 0, &UIMsgText);
}
