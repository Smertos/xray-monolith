////////////////////////////////////////////////////////////////////////////
//	Module 		: luabind_memory_manager_generator.h
//	Created 	: 05.01.2006
//  Modified 	: 23.04.2008
//	Author		: Dmitriy Iassenev
//	Description : memory manager generator
////////////////////////////////////////////////////////////////////////////

#pragma once

#include <type_traits>

#ifndef LUABIND_MEMORY_MANAGER_GENERATOR
#    define LUABIND_MEMORY_MANAGER_GENERATOR
#endif // #ifndef LUABIND_MEMORY_MANAGER_GENERATOR

namespace luabind {

template <typename...>
struct luabind_new_arguments;

// A trivial type stays uninitialized, unless the only argument is an object of
// the same type.
template <typename T, typename... Args>
inline T* luabind_new(Args&&... args)
{
    T* const result = static_cast<T*>(call_allocator(nullptr, sizeof(T)));
    if constexpr (std::is_trivially_default_constructible_v<T> && std::is_trivially_copyable_v<T> && std::is_standard_layout_v<T>
        && !std::is_same_v<luabind_new_arguments<Args...>, luabind_new_arguments<const T&>>
        && !std::is_same_v<luabind_new_arguments<Args...>, luabind_new_arguments<T>>)
        return result;
    else
        return new (result) T(std::forward<Args>(args)...);
}

}
