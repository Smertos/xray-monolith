#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.game.base10;
import xr.game.base11;
import xr.game.base16;
import xr.game.base17;
import xr.game.base22;
import xr.game.common6;
import xr.game.ui.leaf9;
import xr.game.ui3;
#endif
#ifndef XR_MODULES
#include "StdAfx.h"
#endif

#include "UIStats.h"
#ifndef XR_MODULES
#include "UIXmlInit.h"
#include "UIStatsPlayerList.h"
#include "UIStatic.h"
#include "UIFrameWindow.h"
#include "../Level.h"
#include "game_base_space.h"
#endif


CUIStats::CUIStats()
{
}

CUIStats::~CUIStats()
{
}

CUIWindow* CUIStats::InitStats(CUIXml& xml_doc, LPCSTR path, int team)
{
	string256 _path;
	CUIXmlInit::InitScrollView(xml_doc, path, 0, this);
	this->SetFixedScrollBar(false);
	CUIWindow* pWnd = NULL;
	CUIWindow* pTinfo = NULL;

	// players
	CUIStatsPlayerList* pPList = xr_new<CUIStatsPlayerList>();
	pPList->SetTeam(team);
	pPList->Init(xml_doc, strconcat(sizeof(_path), _path, path, ":player_list"));
	pPList->SetMessageTarget(this);
	pWnd = pPList->GetHeader();
	pTinfo = pPList->GetTeamHeader();
	AddWindow(pWnd, true);
	AddWindow(pPList, true);

	if (xml_doc.NavigateToNode(strconcat(sizeof(_path), _path, path, ":spectator_list"), 0))
	{
		// spectators
		pPList = xr_new<CUIStatsPlayerList>();
		pPList->SetTeam(team);
		pPList->Init(xml_doc, _path);
		pPList->SetMessageTarget(this);
		pWnd = pPList->GetHeader();
		AddWindow(pWnd, true);
		AddWindow(pPList, true);
	}

	return pTinfo;
}
