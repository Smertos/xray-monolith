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

#include <luabind/prefix.hpp>
#include <luabind/config.hpp>
#include <luabind/detail/policy.hpp>
#include <luabind/detail/convert_to_lua.hpp>
#include <luabind/detail/pcall.hpp>
#include <luabind/error.hpp>
#include <luabind/detail/stack_utils.hpp>

namespace luabind
{
	namespace detail
	{
		// Pushes the function and the arguments, and calls the function.
		LUABIND_API void call_functor(lua_State* L, const lua_reference& function, const lua_argument* args, int count, int results);

		// The call of a functor that returns nothing. It runs in the destructor.
		template<std::size_t Count>
		class proxy_functor_void_caller
		{
		public:
			template<typename... Args>
			proxy_functor_void_caller(lua_State* L, const lua_reference& function, const Args*... args)
				: m_state(L)
				, m_function(&function)
				, m_args{ make_lua_argument(args)... }
				, m_called(false)
			{
			}

			proxy_functor_void_caller(const proxy_functor_void_caller& rhs)
				: m_state(rhs.m_state)
				, m_function(rhs.m_function)
				, m_called(rhs.m_called)
			{
				std::copy(rhs.m_args, rhs.m_args + Count, m_args);
				rhs.m_called = true;
			}

			~proxy_functor_void_caller() LUABIND_DTOR_NOEXCEPT
			{
				if (!m_called) call(0);
			}

		protected:
			void call(int results)
			{
				m_called = true;
				call_functor(m_state, *m_function, m_args, int(Count), results);
			}

			lua_State* m_state;

		private:
			const lua_reference* m_function;
			lua_argument m_args[Count + 1];
			mutable bool m_called;
		};

		// The call of a functor that returns Ret. It runs when the result is
		// converted, or in the destructor when the result is not used.
		template<typename Ret, std::size_t Count>
		class proxy_functor_caller : public proxy_functor_void_caller<Count>
		{
		public:
			using proxy_functor_void_caller<Count>::proxy_functor_void_caller;

			operator Ret()
			{
				argument_converter<Ret> converter;
				lua_State* L = this->m_state;
				detail::stack_pop p(L, 1); // pop the return value
				this->call(1);

#ifndef LUABIND_NO_ERROR_CHECKING
				if (converter.match(L, LUABIND_DECORATE_TYPE(Ret), -1) < 0)
				{
#ifndef LUABIND_NO_EXCEPTIONS
					throw cast_failed(L, LUABIND_TYPEID(Ret));
#else
					cast_failed_callback_fun e = get_cast_failed_callback();
					if (e) e(L, LUABIND_TYPEID(Ret));

					assert(0 && "the lua function's return value could not be converted."
						"if you want to handle this error use luabind::set_error_callback()");
#endif
				}
#endif
				return converter.apply(L, typename decorated_type<Ret>::type(), -1);
			}
		};

	} // detail

	template<typename Ret>
	class functor
	{
	public:

		functor(lua_State* L, const char* name)
			: L_(L)
		{
			lua_pushstring(L, name);
			lua_gettable(L, LUA_GLOBALSINDEX);
			ref_.set(L_);
		}

		functor()
			: L_(nullptr)
		{
		}

		functor(const functor<Ret>& obj)
			: L_(obj.L_)
			, ref_(obj.ref_)
		{
		}

		// this is a safe substitute for an implicit converter to bool
		typedef void (functor::*member_ptr)() const;
		operator member_ptr() const
		{
			if (is_valid()) return &functor::dummy;
			return nullptr;
		}

		const functor<Ret>& operator=(const functor<Ret>& rhs)
		{
			L_ = rhs.L_;
			ref_ = rhs.ref_;
			return *this;
		}

		bool operator==(const functor<Ret>& rhs) const
		{
			if (!ref_.is_valid() || !rhs.ref_.is_valid()) return false;
			pushvalue();
			rhs.pushvalue();
			const bool result = lua_equal(L_, -1, -2) != 0;
			lua_pop(L_, 2);
			return result;
		}

		bool operator!=(const functor<Ret>& rhs) const
		{
			if (!ref_.is_valid() || !rhs.ref_.is_valid()) return true;
			pushvalue();
			rhs.pushvalue();
			const bool result = lua_equal(L_, -1, -2) == 0;
			lua_pop(L_, 2);
			return result;
		}

		bool is_valid() const { return ref_.is_valid(); }
	
		lua_State* lua_state() const { return L_; }
		void pushvalue() const { ref_.get(L_); }

		void reset()
		{
			L_ = nullptr;
			ref_.reset();
		}

		template<typename... Args>
		auto operator()(const Args&... args) const
		{
			using caller = std::conditional_t<
				std::is_void_v<Ret>,
				detail::proxy_functor_void_caller<sizeof...(Args)>,
				detail::proxy_functor_caller<Ret, sizeof...(Args)>
			>;
			return caller(L_, ref_, &args...);
		}

		functor(lua_State* L, detail::lua_reference const& ref)
			: L_(L)
			, ref_(ref)
		{
		}

	private:

		void dummy() const {}

		lua_State* L_;
		detail::lua_reference ref_;
	};
}
