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
#include <luabind/weak_ref.hpp>
#include <luabind/detail/ref.hpp>
#include <luabind/detail/call_member.hpp>

namespace luabind
{
	namespace detail
	{
		struct wrap_access;

		// implements the selection between dynamic dispatch
		// or default implementation calls from within a virtual
		// function wrapper. The input is the self reference on
		// the top of the stack. Output is the function to call
		// on the top of the stack (the input self reference will
		// be popped)
		LUABIND_API void do_call_member_selection(lua_State* L, char const* name);
	}

	struct wrap_base;

	// Undoes the adoption by C++ of an object that Lua has created. When nothing
	// refers to it any more, Lua calls destroy with the address that is returned
	// here. Returns null if Lua owns the object already.
	LUABIND_API void* return_to_lua(wrap_base& object, void (*destroy)(void*));

	struct wrapped_self_t: weak_ref
	{
		detail::lua_reference m_strong_ref;
	};

	struct wrap_base
	{
		friend struct detail::wrap_access;
		wrap_base() {}

        template<typename R, typename... Args>
        decltype(auto) call(char const* name, const Args&... args) const
		{
            using proxy_type = std::conditional_t<
                std::is_void_v<R>,
                luabind::detail::proxy_member_void_caller<const Args*...>,
                luabind::detail::proxy_member_caller<R, const Args*...>
            >;

			lua_State* L = m_self.state();
			m_self.get(L);
            assert(!lua_isnil(L, -1));
			detail::do_call_member_selection(L, name);

			m_self.get(L);

			return proxy_type(L, std::make_tuple(&args...));
		}

		// Keeps a number that does not change in the table of an object of a script class, where
		// scripts find it first. A value that the script or its class has set stays.
		// Only for a property that scripts cannot write: a write would go to the engine object,
		// and scripts would still read the old number. A name with a setter is refused.
		LUABIND_API void store_member(char const* name, lua_Number value) const;
		LUABIND_API void drop_member(char const* name, lua_Number value) const;

	private:
		// Pushes the table of the class and the table of the object. Pushes nothing and returns
		// null if scripts do not know the object, or if its class is not a script class.
		detail::class_rep* push_members() const;

		wrapped_self_t m_self;
	};

    template<typename R , typename... Args>
    decltype(auto) call_member(wrap_base const* self, char const* fn, Args&&... args)
    {
        return self->call<R>(fn, std::forward<Args>(args)...);
    }

	namespace detail
	{
		struct wrap_access
		{
			static wrapped_self_t const& ref(wrap_base const& b)
			{
				return b.m_self;
			}

			static wrapped_self_t& ref(wrap_base& b)
			{
				return b.m_self;
			}
		};
	}
}
