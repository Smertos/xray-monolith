#pragma once

#include "eatable_item_object.h"
#ifndef XR_MODULES
#include "script_export_space.h"
#endif

class CFoodItem : public CEatableItemObject
{
public:
	CFoodItem();
	virtual ~CFoodItem();
	
	DECLARE_SCRIPT_REGISTER_FUNCTION
};
