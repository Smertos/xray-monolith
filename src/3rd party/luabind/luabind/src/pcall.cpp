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
#include <luabind/detail/pcall.hpp>
#include <luabind/error.hpp>
#include <luabind/lua_include.hpp>
#include <luabind/luabind.hpp>
#include <luabind/functor.hpp>

namespace luabind { namespace detail
{
	int pcall(lua_State *L, int nargs, int nresults)
	{
		pcall_callback_fun e = get_pcall_callback();
		int en = 0;
		if ( e )
		{
			int base = lua_gettop(L) - nargs;
			lua_pushcfunction(L, e);
			lua_insert(L, base);  // push pcall_callback under chunk and args
			en = base;
  		}
		int result = lua_pcall(L, nargs, nresults, en);
		if ( en )
			lua_remove(L, en);  // remove pcall_callback
		return result;
	}

	void call_functor(lua_State* L, const lua_reference& function, const lua_argument* args, int count, int results)
	{
#ifndef LUABIND_NO_ERROR_CHECKING
		if (L == nullptr)
		{
#ifndef LUABIND_NO_EXCEPTIONS
			throw error(L);
#else
			error_callback_fun e = get_error_callback();
			if (e) e(L);

			assert(0 && "tried to call uninitialized functor object."
				"if you want to handle this error use luabind::set_error_callback()");
#endif
		}
#endif
		const int top = lua_gettop(L);
		function.get(L);
		for (int i = 0; i < count; ++i)
			args[i].push(L, args[i].value);

		if (pcall(L, count, results))
		{
#ifndef LUABIND_NO_EXCEPTIONS
			throw luabind::error(L);
#else
			error_callback_fun e = get_error_callback();
			if (e) e(L);
			// The caller expects as many values as after a successful call.
			lua_settop(L, top + results);

			assert(0 && "the lua function threw an error and exceptions are disabled."
				"if you want to handle this error use luabind::set_error_callback()");
#endif
		}
	}

	int resume_impl(lua_State *L, int nargs, int)
	{
		return lua_resume(L, nargs);
	}

}}
