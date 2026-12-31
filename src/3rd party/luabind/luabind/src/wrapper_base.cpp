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
#include "luabind_api.h"
#include <luabind/config.hpp>
#include <luabind/lua_include.hpp>
#include <luabind/detail/class_rep.hpp>
#include <luabind/detail/stack_utils.hpp>
#include <luabind/detail/object_rep.hpp>
#include <luabind/detail/method_rep.hpp>
#include <luabind/luabind.hpp>


namespace luabind
{
	LUABIND_API void* return_to_lua(wrap_base& object, void (*destroy)(void*))
	{
		wrapped_self_t& self = detail::wrap_access::ref(object);
		if (!self.m_strong_ref.is_valid()) return 0;

		lua_State* L = self.state();
		self.m_strong_ref.get(L);
		detail::object_rep* rep = static_cast<detail::object_rep*>(lua_touserdata(L, -1));
		rep->set_destructor(destroy);
		rep->set_flags(rep->flags() | detail::object_rep::owner);
		self.m_strong_ref.reset();
		lua_pop(L, 1);
		return rep->ptr();
	}

	detail::class_rep* wrap_base::push_members() const
	{
		if (!m_self.is_valid()) return 0;

		lua_State* L = m_self.state();
		m_self.get(L);
		const auto rep = static_cast<detail::object_rep*>(lua_touserdata(L, -1));
		if (!rep || !(rep->flags() & detail::object_rep::lua_class))
		{
			lua_pop(L, 1);
			return 0;
		}
		rep->crep()->get_table(L);
		rep->get_lua_table().get(L);
		lua_remove(L, -3); // self
		return rep->crep();
	}

	void wrap_base::store_member(char const* name, lua_Number value) const
	{
		const detail::class_rep* crep = push_members();
		if (!crep) return;

		lua_State* L = m_self.state();
		lua_getfield(L, -1, name);
		lua_getfield(L, -3, name);
		const bool free = lua_isnil(L, -1) && lua_isnil(L, -2) && !crep->has_setter(name);
		lua_pop(L, 2);
		if (free)
		{
			lua_pushnumber(L, value);
			lua_setfield(L, -2, name);
		}
		lua_pop(L, 2);
	}

	void wrap_base::drop_member(char const* name, lua_Number value) const
	{
		if (!push_members()) return;

		lua_State* L = m_self.state();
		lua_getfield(L, -1, name);
		const bool stored = lua_type(L, -1) == LUA_TNUMBER && lua_tonumber(L, -1) == value;
		lua_pop(L, 1);
		if (stored)
		{
			lua_pushnil(L);
			lua_setfield(L, -2, name);
		}
		lua_pop(L, 2);
	}
}

namespace luabind { namespace detail
{
	LUABIND_API void do_call_member_selection(lua_State* L, char const* name)
	{
		object_rep* obj = static_cast<object_rep*>(lua_touserdata(L, -1));
		lua_pop(L, 1); // pop self

		obj->crep()->get_table(L); // push the crep table
		lua_pushstring(L, name);
		lua_gettable(L, -2);
		lua_remove(L, -2); // remove the crep table

		{
			if (!lua_iscfunction(L, -1) || !lua_getupvalue(L, -1, 3)) return;
			detail::stack_pop p(L, 1);
			if (lua_touserdata(L, -1) != reinterpret_cast<void*>(0x1337)) return;
		}

		// this (usually) means the function has not been
		// overridden by lua, call the default implementation
		lua_pop(L, 1);
		obj->crep()->get_default_table(L); // push the crep table
		lua_pushstring(L, name);
		lua_gettable(L, -2);
		assert(!lua_isnil(L, -1));
		lua_remove(L, -2); // remove the crep table
	}
}}
