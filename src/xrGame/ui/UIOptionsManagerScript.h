#pragma once
#ifndef XR_MODULES
#include "../../xrServerEntities/script_export_space.h"
#endif

class CUIOptionsManagerScript
{
public:
	void SaveBackupValues(LPCSTR group);
	void SetCurrentValues(LPCSTR group);
	void SaveValues(LPCSTR group);
	void UndoGroup(LPCSTR group);
	void OptionsPostAccept();
	void SendMessage2Group(LPCSTR group, LPCSTR message);
	bool NeedSystemRestart();
	bool NeedVidRestart();
	LPCSTR GetRendererName(int index);
DECLARE_SCRIPT_REGISTER_FUNCTION
};
