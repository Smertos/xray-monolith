////////////////////////////////////////////////////////////////////////////
//	Module 		: script_property_evaluator_wrapper_inline.h
//	Created 	: 19.03.2004
//  Modified 	: 26.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Script property evaluator wrapper inline functions
////////////////////////////////////////////////////////////////////////////

#pragma once

#ifdef XR_MODULE_UNIT
} extern "C++" {
#endif
IC CScriptPropertyEvaluatorWrapper::CScriptPropertyEvaluatorWrapper(CScriptGameObject* object, LPCSTR evaluator_name) :
	CScriptPropertyEvaluator(object, evaluator_name)
{
}
#ifdef XR_MODULE_UNIT
} export extern "C++" {
#endif
