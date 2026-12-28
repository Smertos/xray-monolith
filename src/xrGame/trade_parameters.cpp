////////////////////////////////////////////////////////////////////////////
//	Module 		: trade_parameters.cpp
//	Created 	: 13.01.2006
//  Modified 	: 13.01.2006
//	Author		: Dmitriy Iassenev
//	Description : trade parameters class
////////////////////////////////////////////////////////////////////////////
#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.main.leaf30;
#endif

#ifndef XR_MODULES
#include "StdAfx.h"
#include "trade_parameters.h"
#endif

CTradeParameters* CTradeParameters::m_instance = 0;

void CTradeParameters::process(action_show, CInifile& ini_file, const shared_str& section)
{
	VERIFY(ini_file.section_exist(section));
	m_show.clear();
	CInifile::Sect& S = ini_file.r_section(section);
	CInifile::SectCIt I = S.Data.begin();
	CInifile::SectCIt E = S.Data.end();
	for (; I != E; ++I)
		if (!(*I).second.size())
			m_show.disable((*I).first);
}
