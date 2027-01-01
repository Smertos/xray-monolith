#pragma once

#include <type_traits>

// Whether net_Relcase of this class does nothing. CGameObject itself only passes the
// call on to script entities. The compiler looks up the class that declares the function
// which T uses, so a new override counts without a change here. What cannot be looked
// up, such as a protected/private override or an ambiguous multiple-inheritance lookup,
// evaluates to false so the object is still notified.
template <typename T>
concept IgnoresNetRelcase = requires
{
	requires std::is_same_v<decltype(&T::net_Relcase), void (CGameObject::*)(CObject*)>;
	requires std::is_same_v<decltype(&T::cast_script_entity), CScriptEntity* (CGameObject::*)()>;
};

template <typename T>
DLL_Pure* create_client_object()
{
	T* const object = xr_new<T>();
	if constexpr (IgnoresNetRelcase<T>)
		object->set_ignores_net_relcase();
	return object->_construct();
}
