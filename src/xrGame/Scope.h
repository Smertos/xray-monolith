///////////////////////////////////////////////////////////////
// Scope.h
// Scope - апгрейд оружия снайперский прицел
///////////////////////////////////////////////////////////////

#pragma once

#ifndef XR_MODULES
#include "inventory_item_object.h"
#include "hud_item_object.h"
#include "script_export_space.h"
#endif

class CScope : public CInventoryItemObject
{
private:
	typedef CInventoryItemObject inherited;
public:
	CScope();
	virtual ~CScope();
DECLARE_SCRIPT_REGISTER_FUNCTION
};
