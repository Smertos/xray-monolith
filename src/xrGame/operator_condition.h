////////////////////////////////////////////////////////////////////////////
//	Module 		: operator_condition.h
//	Created 	: 24.02.2004
//  Modified 	: 24.02.2004
//	Author		: Dmitriy Iassenev
//	Description : Operator condition
////////////////////////////////////////////////////////////////////////////

#pragma once

template <
	typename condition_type_,
	typename value_type_
>
class COperatorConditionAbstract
{
public:
	typedef condition_type_ _condition_type;
	typedef value_type_ _value_type;

protected:
	typedef COperatorConditionAbstract<condition_type_, value_type_> COperatorCondition;

protected:
	_condition_type m_condition;
	u32 m_hash;
	_value_type m_value;

public:
	IC COperatorConditionAbstract(const _condition_type condition, const _value_type value);
	IC const _condition_type& condition() const;
	IC const _value_type& value() const;
	IC const u32& hash_value() const;
	IC bool operator<(const COperatorCondition& condition) const;
	IC bool operator==(const COperatorCondition& condition) const;
};

#ifndef XR_MODULES
#include "operator_condition_inline.h"
#endif
