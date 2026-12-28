///////////////////////////////////////////////////////////////
// Antirad.h
// Antirad - таблетки выводящие радиацию
///////////////////////////////////////////////////////////////


#pragma once

#include "eatable_item_object.h"
#ifndef XR_MODULES
#include "script_export_space.h"
#endif

class CAntirad: public CEatableItemObject {

public:
	CAntirad();
	virtual ~CAntirad();

	DECLARE_SCRIPT_REGISTER_FUNCTION
};
