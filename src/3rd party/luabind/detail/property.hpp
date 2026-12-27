// Copyright (c) 2003 Daniel Wallin and Arvid Norberg

// Permission is hereby granted, free of charge, to any person obtaining a
// copy of this software and associated documentation files (the "Software"),
// to deal in the Software without restriction, including without limitation
// the rights to use, copy, modify, merge, publish, distribute, sublicense,
// and/or sell copies of the Software, and to permit persons to whom the
// Software is furnished to do so, subject to the following conditions:

// The above copyright notice and this permission notice shall be included
// in all copies or substantial portions of the Software.

// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF
// ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED
// TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A
// PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT
// SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR
// ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN
// ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE
// OR OTHER DEALINGS IN THE SOFTWARE.

#pragma once

#include <luabind/config.hpp>
#include <luabind/detail/policy_cons.hpp>

namespace luabind { namespace detail
{
	class object_rep;

	template<typename R, typename C, typename T, typename... Policies>
	int get(R(C::*f)() const, T* obj, lua_State* L, const policy_cons<Policies...> policies)
	{ 
		return returns<R>::call(f, obj, L, policies); 
	}

	template<typename R, typename T, typename U, typename... Policies>
	int get(R(*f)(T), U* obj, lua_State* L, const policy_cons<Policies...> policies)
	{ 
		return returns<R>::call(f, obj, L, policies); 
	}

	template<typename T, typename F, typename... Policies>
	struct get_caller
	{
		static int apply(const void* fn, lua_State* L, ptrdiff_t)
		{
			const F f = *static_cast<const F*>(fn);
			// parameters on the lua stack:
			// 1. object_rep
			// 2. key (property name)
			if constexpr (sizeof...(Policies) == 0)
				return get_direct_call<T>(f)(fn, L);
			else
				return get(f, static_cast<T*>(nullptr), L, policy_cons<Policies...>());
		}
	};

	template<typename R, typename C, typename T, typename A1, typename... Policies>
	int set(R(C::*f)(A1), T* obj, lua_State* L, const policy_cons<Policies...> policies)
	{ 
		return returns<void>::call(f, obj, L, policies); 
	}

	template<typename R, typename T, typename U, typename A1, typename... Policies>
	int set(R(*f)(T, A1), U* obj, lua_State* L, const policy_cons<Policies...> policies) { return returns<void>::call(f, obj, L, policies); }

	template<typename T, typename F, typename... Policies>
	struct set_caller
	{
		static int apply(const void* fn, lua_State* L, ptrdiff_t)
		{
			const F f = *static_cast<const F*>(fn);
			// parameters on the lua stack:
			// 1. object_rep
			// 2. key (property name)
			// 3. value

			// and since call() expects it's first
			// parameter on index 2 we need to
			// remove the key-parameter (parameter 2).
			lua_remove(L, 2);
			if constexpr (sizeof...(Policies) == 0)
				return get_direct_call<T>(f)(fn, L);
			else
				return luabind::detail::set(f, static_cast<T*>(nullptr), L, policy_cons<Policies...>());
		}
	};

	using match_fun_ptr = int (*)(lua_State*, ptrdiff_t);

	template<typename T, typename... Policies>
	struct set_matcher
	{
		static int apply(lua_State* L, int index)
		{
		    using converter_policy = typename find_conversion_policy<1, Policies...>::type;
			typedef typename converter_policy::template generate_converter<T, Direction::lua_to_cpp>::type converter;
			return converter::match(L, typename decorated_type<T>::type(), index);
		}
	};

	template<typename T, typename Param, typename... Policies>
	match_fun_ptr gen_set_matcher(void (*)(T, Param), const policy_cons<Policies...>)
	{
		return set_matcher<Param, Policies...>::apply;
	}

    template<typename T, typename Param, typename... Policies>
	match_fun_ptr gen_set_matcher(void (T::*)(Param), const policy_cons<Policies...>)
	{
		return set_matcher<Param, Policies...>::apply;
	}

	// Returns the object that holds the property.
	LUABIND_API void* get_property_owner(lua_State* L, ptrdiff_t pointer_offset);

	// TODO: add support for policies
	template<typename T, typename D, typename... Policies>
	struct auto_set
	{
		static int apply(const void* fn, lua_State* L, ptrdiff_t pointer_offset)
		{
			const auto member = *static_cast<D T::* const*>(fn);
			const int nargs = lua_gettop(L);

			// parameters on the lua stack:
			// 1. object_rep
			// 2. key (property name)
			// 3. value
			T* ptr = static_cast<T*>(get_property_owner(L, pointer_offset));

			typedef typename find_conversion_policy<1, Policies...>::type converter_policy;
			typename converter_policy::template generate_converter<D, Direction::lua_to_cpp>::type converter;
			ptr->*member = converter.apply(L, typename decorated_type<D>::type(), 3);

			const int nret = lua_gettop(L) - nargs;

			if constexpr (sizeof...(Policies) != 0)
			{
				const int indices[] = { 1, nargs + nret, 3 };
				policy_list_postcall<Policies...>::apply(L, indices);
			}

			return nret;
		}
	};

	// TODO: add support for policies
	template<typename T, typename D, typename... Policies>
	struct auto_get
	{
		static int apply(const void* fn, lua_State* L, ptrdiff_t pointer_offset)
		{
			const auto member = *static_cast<D T::* const*>(fn);
			const int nargs = lua_gettop(L);

			// parameters on the lua stack:
			// 1. object_rep
			// 2. key (property name)
			T* ptr = static_cast<T*>(get_property_owner(L, pointer_offset));

			typedef typename find_conversion_policy<0, Policies...>::type converter_policy;
			typename converter_policy::template generate_converter<D, Direction::cpp_to_lua>::type converter;
			converter.apply(L, ptr->*member);

			const int nret = lua_gettop(L) - nargs;

			if constexpr (sizeof...(Policies) != 0)
			{
				const int indices[] = { 1, nargs + nret };
				policy_list_postcall<Policies...>::apply(L, indices);
			}

			return nret;
		}
	};

}}
