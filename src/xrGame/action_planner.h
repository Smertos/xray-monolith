////////////////////////////////////////////////////////////////////////////
//	Module 		: action_planner.h
//	Created 	: 28.01.2004
//  Modified 	: 10.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Action planner
////////////////////////////////////////////////////////////////////////////

#pragma once

#ifndef XR_MODULES
#include "problem_solver.h"
#include "action_base.h"
#include "property_evaluator.h"
#include "property_storage.h"
#include "script_export_space.h"
#endif
#include "ai_debug.h"

class CScriptGameObject;

template <
	typename _object_type,
	bool _reverse_search = false,
	typename world_operator_ = CActionBase<_object_type>,
	typename condition_evaluator_ = CPropertyEvaluator<_object_type>,
	typename world_operator_ptr_ = world_operator_*,
	typename condition_evaluator_ptr_ = condition_evaluator_*>
class CActionPlanner :
	public ::CProblemSolver<
		GraphEngineSpace::CWorldProperty,
		GraphEngineSpace::CWorldState,
		world_operator_,
		condition_evaluator_,
		u32,
		_reverse_search,
		world_operator_ptr_,
		condition_evaluator_ptr_
	>
{
public:
	using problem_solver_type = ::CProblemSolver<
		GraphEngineSpace::CWorldProperty,
		GraphEngineSpace::CWorldState,
		world_operator_,
		condition_evaluator_,
		u32,
		_reverse_search,
		world_operator_ptr_,
		condition_evaluator_ptr_
	>;
	using inherited = problem_solver_type;
	using _action_id_type = typename inherited::_edge_type;
	using _condition_type = typename inherited::_condition_type;
	using COperator = typename inherited::COperator;
	using CConditionEvaluator = typename inherited::CConditionEvaluator;
	using _value_type = typename inherited::_value_type;
	using _edge_type = typename inherited::_edge_type;
	using _operator_ptr = typename inherited::_operator_ptr;
	using _condition_evaluator_ptr = typename inherited::_condition_evaluator_ptr;
	using EVALUATORS = typename inherited::EVALUATORS;
	using OPERATOR_VECTOR = typename inherited::OPERATOR_VECTOR;

	typedef GraphEngineSpace::CWorldProperty CWorldProperty;
	typedef GraphEngineSpace::CWorldState CWorldState;
	typedef world_operator_ _world_operator;

protected:
	bool m_initialized;
	_action_id_type m_current_action_id;

#ifdef LOG_ACTION
public:
	bool						m_use_log;
	string64					m_temp_string;

public:
	virtual	void				set_use_log				(bool value);
#endif

public:
	_object_type* m_object;
	CPropertyStorage m_storage;
	bool m_loaded;
	bool m_solving;

#ifdef LOG_ACTION
public:
	virtual LPCSTR				action2string			(const _action_id_type &action_id);
	virtual LPCSTR				property2string			(const _condition_type &action_id);
	virtual LPCSTR				object_name				() const;
	virtual void				show					(LPCSTR offset = "");
	IC		void				show_current_world_state();
	IC		void				show_target_world_state	();
#endif

public:
	CActionPlanner();
	virtual ~CActionPlanner();
	virtual void setup(_object_type* object);
	virtual void update();
	// Called at the action-switch decision point in update() (action_planner_inline.h), only when a
	// switch is proposed (current != solution front). Default allows every switch; a derived planner
	// may veto to keep the current action executing. Base behavior = vanilla for every planner.
	virtual bool allow_action_switch(const _action_id_type& /*from_action_id*/, const _action_id_type& /*to_action_id*/) { return (true); }
	virtual void finalize();
	IC COperator& action(const _action_id_type& action_id);
	IC CConditionEvaluator& evaluator(const _condition_type& evaluator_id);
	IC _action_id_type current_action_id() const;
	IC COperator& current_action();
	IC bool initialized() const;
	IC void add_condition(_world_operator* action, _condition_type condition_id, _value_type condition_value);
	IC void add_effect(_world_operator* action, _condition_type condition_id, _value_type condition_value);
	IC virtual void add_operator(const _edge_type& operator_id, _operator_ptr operator_value);
	IC virtual void remove_operator(const _edge_type& operator_id);
	IC virtual void add_evaluator(const _condition_type& condition_id, _condition_evaluator_ptr evaluator);
	IC virtual void remove_evaluator(const _condition_type& condition_id);
	IC _object_type& object() const;
	virtual void save(NET_Packet& packet);
	virtual void load(IReader& packet);

DECLARE_SCRIPT_REGISTER_FUNCTION
};

typedef CActionPlanner<CScriptGameObject> CScriptActionPlanner;
#ifdef XR_MODULE_UNIT
} extern "C++" {
#endif
template <>
void CScriptActionPlanner::script_register(lua_State* L);
#ifdef XR_MODULE_UNIT
} export extern "C++" {
#endif

#include "action_planner_inline.h"
