#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.base21;
import xr.game.main.leaf10;
#endif
#ifndef XR_MODULES
#include "StdAfx.h"
#include "UIPanelsClassFactory.h"
#include "game_base.h"
#include "UITeamPanels.h"
#endif

UIPanelsClassFactory::UIPanelsClassFactory()
{
}

UIPanelsClassFactory::~UIPanelsClassFactory()
{
}

UITeamState* UIPanelsClassFactory::CreateTeamPanel(shared_str const& teamName, UITeamPanels* teamPanels)
{
	if (teamName == "greenteam")
	{
		return xr_new<UITeamState>(etGreenTeam, teamPanels);
	}
	else if (teamName == "blueteam")
	{
		return xr_new<UITeamState>(etBlueTeam, teamPanels);
	}
	else if (teamName == "spectatorsteam")
	{
		return xr_new<UITeamState>(etSpectatorsTeam, teamPanels);
	}
	else if (teamName == "greenteam_pending")
	{
		return xr_new<UITeamState>(etGreenTeam, teamPanels);
	}
	else if (teamName == "blueteam_pending")
	{
		return xr_new<UITeamState>(etBlueTeam, teamPanels);
	}
	return NULL;
}
