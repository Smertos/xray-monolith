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

#include <luabind/detail/signature_match.hpp>
#include <luabind/detail/call_function.hpp>
#include <luabind/detail/get_overload_signature.hpp>
#include <luabind/detail/overload_rep_base.hpp>

#include <luabind/scope.hpp>
#include <luabind/detail/calc_has_arg.hpp>
#include <luabind/detail/call.hpp>

namespace luabind
{
	namespace detail
	{

		namespace free_functions
		{

			struct overload_rep: public overload_rep_base
			{
				overload_rep(LUABIND_TYPE_INFO const* params, const int param_count, const int arity, const match_fun_t match, const lua_callback& fn)
					: fun(fn)
				{
					m_params_.assign(params, params + param_count);
					m_arity = arity;
					m_match_fun = match;
				}

				bool operator==(const overload_rep& o) const
				{
					if (o.m_arity != m_arity) return false;
					if (o.m_params_.size() != m_params_.size()) return false;
					for (size_t i = 0; i < m_params_.size(); ++i)
						if (!(LUABIND_TYPE_INFO_EQUAL(m_params_[i], o.m_params_[i]))) return false;
					return true;
				}

				int call(lua_State* L) const { return fun(L); }

				// the function to be called when this overload is invoked
				lua_callback fun;

				// the types of the parameter it takes
				vector_class<LUABIND_TYPE_INFO> m_params_;

                char end;
			};

    		struct LUABIND_API function_rep
			{
				function_rep(const char* name): m_name(name) {}
				void add_overload(const free_functions::overload_rep& o);

				const vector_class<overload_rep>& overloads() const noexcept { return m_overloads; }

				const char* name() const { return m_name; }

			private:
				const char* m_name;

				// this have to be write protected, since each time an overload is
				// added it has to be checked for existence. add_overload() should
				// be used.
#pragma warning(push)
#pragma warning(disable:4251)
				vector_class<free_functions::overload_rep> m_overloads;
#pragma warning(pop)
			};

			template<typename... Policies>
			struct maybe_yield
			{
				static int apply(lua_State* L, int nret)
				{
					return ret(L, nret, has_yield<Policies...>());
				}

				static int ret(lua_State* L, int nret, std::true_type)
				{
					return lua_yield(L, nret);
				}

				static int ret(lua_State*, int nret, std::false_type)
				{
					return nret;
				}
			};

		
			template<typename T>
			struct returns
			{
			private:

                template <typename U, size_t Index, typename... Policies>
                static auto genConverter()
                {
                    using converter_policy = typename find_conversion_policy<Index + 1, Policies...>::type;
                    return typename converter_policy::template generate_converter<U, Direction::lua_to_cpp>::type();
                }

                template <typename... Ts, size_t... Indices, typename... Policies>
                static auto generateConverters(const std::index_sequence<Indices...>, const policy_cons<Policies...>)
                {
                    return std::make_tuple(
                        genConverter<Ts, Indices, Policies...>()...
                    );
                }

                template <typename U, size_t Index, typename Conv, typename... Policies>
                static decltype(auto) apply(lua_State* L, Conv& conv, const policy_cons<Policies...>)
                {
                    return conv.apply(L, decorated_type<U>::get(), calc_has_arg_v<1, 1, Index, Policies...>);
                }

                template <typename U, size_t Index, typename Conv, typename... Policies>
                static void postcall(lua_State* L, Conv& conv, const policy_cons<Policies...>)
                {
                    conv.converter_postcall(L, decorated_type<U>::get(), calc_has_arg_v<1, 1, Index, Policies...>);
                }

                template <typename... Args, typename... Converters, size_t... Indices, typename... Policies>
                static void callApply(T(*f)(Args...), lua_State* L, std::tuple<Converters...>& converters, const std::index_sequence<Indices...>,
                                      const policy_cons<Policies...> policies, std::false_type /*is_void<T>*/)
                {
                    using converter_policy_ret = typename find_conversion_policy<0, Policies...>::type;
                    typename converter_policy_ret::template generate_converter<T, Direction::cpp_to_lua>::type converter_ret;

                    converter_ret.apply(L, f(apply<Args, Indices>(L, std::get<Indices>(converters), policies)...));
                }

                template <typename... Args, typename... Converters, size_t... Indices, typename... Policies>
                static void callApply(T(*f)(Args...), lua_State* L, std::tuple<Converters...>& converters, const std::index_sequence<Indices...>,
                                      const policy_cons<Policies...> policies, std::true_type /*is_void<T>*/)
                {
                    f(apply<Args, Indices>(L, std::get<Indices>(converters), policies)...);
                }

                template <typename... Args, typename... Converters, size_t... Indices, typename... Policies>
                static void callPostcall(lua_State* L, std::tuple<Converters...>& converters, const std::index_sequence<Indices...>, const policy_cons<Policies...> policies)
                {
                    const int expander [] = { 0, (postcall<Args, Indices>(L, std::get<Indices>(converters), policies), 0)... };
                    (void) expander;
                }

                template <typename... Policies, size_t... Indices>
                static void callPolicyListPostcall(lua_State* L, const int second, const std::index_sequence<Indices...>)
                {
                    const int indices [] =
                    {
                        -1,
                        /*nargs + nret*/second,
                        calc_has_arg_v<1, 1, Indices, Policies...>...
                    };

                    policy_list_postcall<Policies...>::apply(L, indices);
                }

			public:

                template<typename... Args, typename... Policies>
                static int call(T(*f)(Args...), lua_State* L, const policy_cons<Policies...> policies)
                {
                    const int nargs = lua_gettop(L);
                    const auto indices = std::make_index_sequence<sizeof...(Args)>();
                    auto converters = generateConverters<Args...>(indices, policies);

                    callApply(f, L, converters, indices, policies, std::is_void<T>());
                    callPostcall<Args...>(L, converters, indices, policies);

                    const int nret = lua_gettop(L) - nargs;
                    callPolicyListPostcall<Policies...>(L, nargs + nret, indices);

                    return maybe_yield<Policies...>::apply(L, nret);
                }
			};

            template<typename R, typename... Args, typename... Policies>
            int call(R(*f)(Args...), lua_State* L, const policy_cons<Policies...> policies)
            {
                return free_functions::returns<R>::call(f, L, policies);
            }

            template<typename R, typename... Args, typename... Policies>
            static int match(R(*)(Args...), lua_State* L, const policy_cons<Policies...> policies)
            {
                return match_params<Args...>(L, 1, policies);
            }

			template<typename F, typename... Policies>
			struct function_callback_s
			{
				static int apply(const void* fn, lua_State* L)
				{
					return free_functions::call(*static_cast<const F*>(fn), L, policy_cons<Policies...>());
				}
			};

			template<typename F, typename... Policies>
			struct match_function_callback_s
			{
				static int apply(lua_State* L)
				{
					F fptr = nullptr;
					return free_functions::match(fptr, L, policy_cons<Policies...>());
				}

				static int callback(lua_State* L)
				{
					F fptr = nullptr;
					return free_functions::match(fptr, L, policy_cons<Policies...>());
				}
			};

			LUABIND_API int function_dispatcher(lua_State* L);
		}
	}

	namespace detail
	{
		struct LUABIND_API function_registration : detail::registration
		{
			function_registration(const char* name, detail::free_functions::overload_rep&& overload)
				: m_name(name)
				, m_overload(std::move(overload))
			{}

			void register_(lua_State* L) const override;

			char const* m_name;
			detail::free_functions::overload_rep m_overload;
		};

		// Registers a function without policies.
		LUABIND_API scope make_function(
			const char* name
			, LUABIND_TYPE_INFO const* params
			, int param_count
			, overload_rep_base::match_fun_t match
			, lua_callback::invoke_t invoke
			, const void* fn
			, std::size_t fn_size);

		template<typename R, typename... Args>
		scope make_function(const char* name, R(*f)(Args...))
		{
			LUABIND_TYPE_INFO const params[] = { &typeid(Args)..., nullptr };
			return make_function(name, params, sizeof...(Args), &match_arguments<1, Args...>,
				&direct_call<std::index_sequence_for<Args...>, R, Args...>::function, &f, detail::stored_callable<decltype(f)>::size);
		}

		template<typename R, typename... Args, typename... Policies>
		scope make_function(const char* name, R(*f)(Args...), const policy_cons<Policies...>)
		{
			using F = R(*)(Args...);
			LUABIND_TYPE_INFO const params[] = { &typeid(Args)..., nullptr };
			free_functions::overload_rep o(
				params, sizeof...(Args), calc_has_arg_v<0, 1, sizeof...(Args), Policies...>,
				&free_functions::match_function_callback_s<F, Policies...>::apply,
				lua_callback(&free_functions::function_callback_s<F, Policies...>::apply, &f, detail::stored_callable<decltype(f)>::size));
#ifndef LUABIND_NO_ERROR_CHECKING
			o.set_sig_fun(&detail::get_free_function_signature<F>::apply);
#endif
			return scope(luabind_new<function_registration>(name, std::move(o)));
		}
	}

	template<typename F, typename... Policies>
	scope def(const char* name, F f, const detail::policy_cons<Policies...> policies)
	{
		return detail::make_function(name, f, policies);
	}

	template<typename F>
	scope def(const char* name, F f)
	{
#ifdef LUABIND_NO_ERROR_CHECKING
		return detail::make_function(name, f);
#else
		return detail::make_function(name, f, detail::policy_cons<>());
#endif
	}

	// deprecated
	template<typename F, typename... Policies>
	void function(lua_State* L, const char* name, F f, const detail::policy_cons<Policies...> p)
	{
		module(L)[def(name, f, p)];
	}

	// deprecated
	template<typename F>
	void function(lua_State* L, const char* name, F f)
	{
		luabind::function(L, name, f, detail::policy_cons<>());
	}

} // namespace luabind
