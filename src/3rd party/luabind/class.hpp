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

/*
	ISSUES:
	------------------------------------------------------

	* solved for member functions, not application operator *
	if we have a base class that defines a function a derived class must be able to
	override that function (not just overload). Right now we just add the other overload
	to the overloads list and will probably get an ambiguity. If we want to support this
	each method_rep must include a vector of type_info pointers for each parameter.
	Operators do not have this problem, since operators always have to have
	it's own type as one of the arguments, no ambiguity can occur. Application
	operator, on the other hand, would have this problem.
	Properties cannot be overloaded, so they should always be overridden.
	If this is to work for application operator, we really need to specify if an application
	operator is const or not.

	If one class registers two functions with the same name and the same
	signature, there's currently no error. The last registered function will
	be the one that's used.
	How do we know which class registered the function? If the function was
	defined by the base class, it is a legal operation, to override it.
	we cannot look at the pointer offset, since it always will be zero for one of the bases.



	TODO:
	------------------------------------------------------

 	finish smart pointer support
		* the adopt policy should not be able to adopt pointers to held_types. This
		must be prohibited.
		* name_of_type must recognize holder_types and not return "custom"

	document custom policies, custom converters

	store the instance object for policies.

	support the __concat metamethod. This is a bit tricky, since it cannot be
	treated as a normal operator. It is a binary operator but we want to use the
	__tostring implementation for both arguments.
	
*/

#include <luabind/prefix.hpp>
#include <luabind/config.hpp>

#include <string>
#include <map>
#include <vector>
#include <cassert>

#include <sm_boost/typelist.hpp>
#include <sm_boost/boost_legacy.h>

#include <luabind/config.hpp>
#include <luabind/scope.hpp>
#include <luabind/detail/class_rep.hpp>
#include <luabind/detail/object_rep.hpp>
#include <luabind/back_reference.hpp>
#include <luabind/detail/decorate_type.hpp>
#include <luabind/detail/signature_match.hpp>
#include <luabind/detail/constructor.hpp>
#include <luabind/detail/call.hpp>
#include <luabind/detail/primitives.hpp>
#include <luabind/detail/property.hpp>
#include <luabind/detail/typetraits.hpp>
#include <luabind/detail/method_rep.hpp>
#include <luabind/detail/construct_rep.hpp>
#include <luabind/detail/calc_arity.hpp>
#include <luabind/detail/call_member.hpp>
#include <luabind/detail/enum_maker.hpp>
#include <luabind/detail/get_signature.hpp>
#include <luabind/detail/implicit_cast.hpp>
#include <luabind/detail/operator_id.hpp>
#include <luabind/detail/pointee_typeid.hpp>
#include <luabind/detail/link_compatibility.hpp>
#include <luabind/raw_policy.hpp>

// to remove the 'this' used in initialization list-warning
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable: 4355)
#endif

namespace luabind
{	
	namespace detail
	{
		template<class Derived> struct operator_;
	}

	using detail::type;

	template<class T, typename... Xs>
	struct class_;

    inline std::in_place_t* get_const_holder(...)
    {
        return nullptr;
    }

	namespace detail
	{
		template<typename T>
		struct is_bases : public std::false_type
		{
		};

        template<typename... Ts>
        struct is_bases<bases<Ts...>> : public std::true_type
        {
        };

		// Finds the bases, the wrapper and the holder in the arguments of
		// class_ after the class T. The first argument of each kind counts.
		template<typename T, typename... Xs>
		struct class_parameters
		{
			using bases_t = no_bases;
			using wrapped_t = std::in_place_t;
			using held_t = std::in_place_t;
		};

		template<typename T, typename X, typename... Xs>
		struct class_parameters<T, X, Xs...>
		{
			using next = class_parameters<T, Xs...>;
			static constexpr bool is_base = is_bases<X>::value || std::is_base_of_v<X, T>;
			static constexpr bool is_wrapper = std::is_base_of_v<T, X>;

			using bases_t = std::conditional_t<is_base, X, typename next::bases_t>;
			using wrapped_t = std::conditional_t<is_wrapper, X, typename next::wrapped_t>;
			using held_t = std::conditional_t<is_base || is_wrapper, typename next::held_t, X>;
		};

		// Calls a method or a function that stands for one.
		template<typename Fn, typename Class, typename... Policies>
		struct mem_fn_callback
		{
			static int apply(const void* fn, lua_State* L)
			{
				return call(*static_cast<const Fn*>(fn), static_cast<Class*>(nullptr), L, policy_cons<Policies...>());
			}
		};

		template<typename Fn, typename Class, typename... Policies>
		struct mem_fn_matcher
		{
			static int apply(lua_State* L)
			{
				return match(static_cast<Fn>(nullptr), L, static_cast<Class*>(nullptr), policy_cons<Policies...>());
			}
		};

		template<typename Class, typename... Policies, typename Fn>
		lua_callback make_callback(Fn fn)
		{
			if constexpr (sizeof...(Policies) == 0)
				return lua_callback(get_direct_call<Class>(fn), &fn, detail::stored_callable<decltype(fn)>::size);
			else
				return lua_callback(&mem_fn_callback<Fn, Class, Policies...>::apply, &fn, detail::stored_callable<decltype(fn)>::size);
		}

		struct pure_virtual_tag
		{
			static void precall(lua_State*, index_map const&) {}
			static void postcall(lua_State*, index_map const&) {}
		};

		template<typename... Policies>
        struct has_pure_virtual;

        template<typename T>
        struct has_pure_virtual<T> : public std::is_same<pure_virtual_tag, T>
        {
        };

        template<typename T, typename... Policies>
        struct has_pure_virtual<T, Policies...> : public std::conditional_t<
                                                            std::is_same_v<pure_virtual_tag, T>,
                                                            std::true_type,
                                                            has_pure_virtual<Policies...>
	                                                     >
		{
		};

		template<>
		struct has_pure_virtual<> : public std::false_type
		{
		};

		// prints the types of the values on the stack, in the
		// range [start_index, lua_gettop()]

		LUABIND_API string_class stack_content_by_name(lua_State* L, int start_index);
	
		struct LUABIND_API create_class
		{
			static int stage1(lua_State* L);
			static int stage2(lua_State* L);
		};

		// if the class is held by a smart pointer, we need to be able to
		// implicitly dereference the pointer when needed.

		template<typename UnderlyingT, typename HeldT>
		struct extract_underlying_type
		{
			static void* extract(void* ptr)
			{
				HeldT& held_obj = *reinterpret_cast<HeldT*>(ptr);
				UnderlyingT* underlying_ptr = static_cast<UnderlyingT*>(get_pointer(held_obj));
				return underlying_ptr;
			}
		};

		template<typename UnderlyingT, typename HeldT>
		struct extract_underlying_const_type
		{
			static const void* extract(void* ptr)
			{
				HeldT& held_obj = *reinterpret_cast<HeldT*>(ptr);
				const UnderlyingT* underlying_ptr = static_cast<const UnderlyingT*>(get_pointer(held_obj));
				return underlying_ptr;
			}
		};

		template<typename HeldType>
		struct internal_holder_extractor
		{
			using extractor_fun = void*(*)(void*);

			template<class T>
			static extractor_fun apply(detail::type<T>)
			{
				return &detail::extract_underlying_type<T, HeldType>::extract;
			}
		};

		template<>
		struct internal_holder_extractor<std::in_place_t>
		{
			using extractor_fun = void*(*)(void*);

			template<class T>
			static extractor_fun apply(detail::type<T>)
			{
				return nullptr;
			}
		};


		template<typename HeldType, typename ConstHolderType>
		struct convert_holder
		{
			static void apply(void* holder, void* target)
			{
				new(target) ConstHolderType(*reinterpret_cast<HeldType*>(holder));
			};
		};


		template<typename HeldType>
		struct const_converter
		{
			using converter_fun = void(*)(void*, void*);

			template<class ConstHolderType>
			static converter_fun apply(ConstHolderType*)
			{
				return &detail::convert_holder<HeldType, ConstHolderType>::apply;
			}
		};

		template<>
		struct const_converter<std::in_place_t>
		{
			using converter_fun = void(*)(void*, void*);

			template<class T>
			static converter_fun apply(T*)
			{
				return nullptr;
			}
		};




		template<typename HeldType>
		struct internal_const_holder_extractor
		{
			using extractor_fun = const void*(*)(void*);

			template<class T>
			static extractor_fun apply(detail::type<T>)
			{
				return get_extractor(detail::type<T>(), luabind::get_const_holder(static_cast<HeldType*>(nullptr)));
			}
		private:
			template<class T, class ConstHolderType>
			static extractor_fun get_extractor(detail::type<T>, ConstHolderType*)
			{
				return &detail::extract_underlying_const_type<T, ConstHolderType>::extract;
			}
		};

		template<>
		struct internal_const_holder_extractor<std::in_place_t>
		{
			using extractor_fun = const void*(*)(void*);

			template<class T>
			static extractor_fun apply(detail::type<T>)
			{
				return nullptr;
			}
		};



		// this is simply a selector that returns the type_info
		// of the held type, or invalid_type_info if we don't have
		// a held_type
		template<typename HeldType>
		struct internal_holder_type
		{
			static LUABIND_TYPE_INFO apply()
			{
				return LUABIND_TYPEID(HeldType);
			}
		};

		template<>
		struct internal_holder_type<std::in_place_t>
		{
			static LUABIND_TYPE_INFO apply()
			{
				return LUABIND_INVALID_TYPE_INFO;
			}
		};


		// this is the actual held_type constructor
		template<typename HeldType, typename T>
		struct internal_construct_holder
		{
			static void apply(void* target, void* raw_pointer)
			{
				new(target) HeldType(static_cast<T*>(raw_pointer));
			}
		};

		// this is the actual held_type default constructor
		template<typename HeldType, typename T>
		struct internal_default_construct_holder
		{
			static void apply(void* target)
			{
				new(target) HeldType();
			}
		};

		// the following two functions are the ones that returns
		// a pointer to a held_type_constructor, or 0 if there
		// is no held_type
		template<typename HeldType>
		struct holder_constructor
		{
			using constructor = void(*)(void*,void*);
			template<typename T>
			static constructor apply(detail::type<T>)
			{
				return &internal_construct_holder<HeldType, T>::apply;
			}
		};

		template<>
		struct holder_constructor<std::in_place_t>
		{
			using constructor = void(*)(void*,void*);
			template<typename T>
			static constructor apply(detail::type<T>)
			{
				return nullptr;
			}
		};

		// the following two functions are the ones that returns
		// a pointer to a const_held_type_constructor, or 0 if there
		// is no held_type
		template<typename HolderType>
		struct const_holder_constructor
		{
			using constructor = void(*)(void*,void*);
			template<typename T>
			static constructor apply(detail::type<T>)
			{
				return get_const_holder_constructor(detail::type<T>(), luabind::get_const_holder(static_cast<HolderType*>(nullptr)));
			}

		private:

			template<typename T, typename ConstHolderType>
				static constructor get_const_holder_constructor(detail::type<T>, ConstHolderType*)
			{
				return &internal_construct_holder<ConstHolderType, T>::apply;
			}
		};

		template<>
		struct const_holder_constructor<std::in_place_t>
		{
			using constructor = void(*)(void*,void*);
			template<typename T>
			static constructor apply(detail::type<T>)
			{
				return nullptr;
			}
		};


		// the following two functions are the ones that returns
		// a pointer to a held_type_constructor, or 0 if there
		// is no held_type. The holder_type is default constructed
		template<typename HeldType>
		struct holder_default_constructor
		{
			using constructor = void(*)(void*);
			template<typename T>
			static constructor apply(detail::type<T>)
			{
				return &internal_default_construct_holder<HeldType, T>::apply;
			}
		};

		template<>
		struct holder_default_constructor<std::in_place_t>
		{
			using constructor = void(*)(void*);
			template<typename T>
			static constructor apply(detail::type<T>)
			{
				return nullptr;
			}
		};


		// the following two functions are the ones that returns
		// a pointer to a const_held_type_constructor, or 0 if there
		// is no held_type. The constructed held_type is default
		// constructed
		template<typename HolderType>
		struct const_holder_default_constructor
		{
			using constructor = void(*)(void*);
			template<typename T>
			static constructor apply(detail::type<T>)
			{
				return get_const_holder_default_constructor(detail::type<T>(), luabind::get_const_holder(static_cast<HolderType*>(nullptr)));
			}

		private:

			template<typename T, typename ConstHolderType>
			static constructor get_const_holder_default_constructor(detail::type<T>, ConstHolderType*)
			{
				return &internal_default_construct_holder<ConstHolderType, T>::apply;
			}
		};

		template<>
		struct const_holder_default_constructor<std::in_place_t>
		{
			using constructor = void(*)(void*);
			template<typename T>
			static constructor apply(detail::type<T>)
			{
				return nullptr;
			}
		};




		// this is a selector that returns the size of the held_type
		// or 0 if we don't have a held_type
		template <typename HolderType>
		struct internal_holder_size
		{
			static int apply() { return get_internal_holder_size(luabind::get_const_holder(static_cast<HolderType*>(nullptr))); }
		private:
			template<typename ConstHolderType>
			static int get_internal_holder_size(ConstHolderType*)
			{
				return std::max(sizeof(HolderType), sizeof(ConstHolderType));
			}
		};

		template <>
		struct internal_holder_size<std::in_place_t>
		{
			static int apply() {	return 0; }
		};


		// if we have a held type, return the destructor to it
		// note the difference. The held_type should only be destructed (not deleted)
		// since it's constructed in the lua userdata
		template<typename HeldType>
		struct internal_holder_destructor
		{
			using destructor_t = void(*)(void*);
			template<typename T>
			static destructor_t apply(detail::type<T>)
			{
				return &detail::destruct_only_s<HeldType>::apply;
			}
		};

		// if we don't have a held type, return the destructor of the raw type
		template<>
		struct internal_holder_destructor<std::in_place_t>
		{
			using destructor_t = void(*)(void*);
			template<typename T>
			static destructor_t apply(detail::type<T>)
			{
				return &detail::delete_s<T>::apply;
			}
		};

		
		// if we have a held type, return the destructor to it's const version
		template<typename HolderType>
		struct internal_const_holder_destructor
		{
			using destructor_t = void(*)(void*);
			template<typename T>
			static destructor_t apply(detail::type<T>)
			{
				return const_holder_type_destructor(luabind::get_const_holder(static_cast<HolderType*>(0)));
			}

		private:

			template<typename ConstHolderType>
			static destructor_t const_holder_type_destructor(ConstHolderType*)
			{
				return &detail::destruct_only_s<ConstHolderType>::apply;
			}

		};

		// if we don't have a held type, return the destructor of the raw type
		template<>
		struct internal_const_holder_destructor<std::in_place_t>
		{
			using destructor_t = void(*)(void*);
			template<typename T>
			static destructor_t apply(detail::type<T>)
			{
				return nullptr;
			}
		};




		template<typename HolderType>
		struct get_holder_alignment
		{
			static int apply()
			{
				return internal_alignment(luabind::get_const_holder(static_cast<HolderType*>(nullptr)));
			}

		private:

			template<typename ConstHolderType>
			static int internal_alignment(ConstHolderType*)
			{
				return std::max(alignof(HolderType), alignof(ConstHolderType));
			}
		};

		template<>
		struct get_holder_alignment<std::in_place_t>
		{
			static int apply()
			{
				return 1;
			}
		};


	} // detail

	namespace detail {

        template <typename T>
        struct static_scope
        {
            static_scope(T&& self)
                : self(std::move(self))
            {
            }

            T operator[](scope&& s) &&
            {
                self.add_inner_scope(std::move(s));
                return std::move(self);
            }

            static_scope(const static_scope&) = delete;

            static_scope(static_scope&& that) noexcept
                : self(std::move(that.self))
            {
            }

            static_scope& operator= (const static_scope&) = delete;

            static_scope& operator= (static_scope&& that) noexcept
            {
                self = std::move(that);
                return *this;
            }

        private:

            T self;
        };

		struct class_registration;

		struct LUABIND_API class_base : scope
		{
		public:
			class_base(char const* name);

            class_base(const class_base&) = delete;
            class_base(class_base&& that) noexcept
                : scope(std::move(that)),
                  m_registration(that.m_registration)
            {
                that.m_registration = nullptr;
            }

            class_base& operator= (const class_base&) = delete;

            class_base& operator= (class_base&& that) noexcept
            {
                scope::operator=(std::move(that));
                std::swap(m_registration, that.m_registration);
                return *this;
            }

			struct base_desc
			{
				LUABIND_TYPE_INFO type;
				ptrdiff_t ptr_offset;
			};

			void init(
				LUABIND_TYPE_INFO type
				, LUABIND_TYPE_INFO holder_type
				, LUABIND_TYPE_INFO const_holder_type
				, void*(*extractor)(void*)
				, const void*(*const_extractor)(void*)
				, void(*const_converter)(void*,void*)
				, void(*holder_constructor)(void*,void*)
				, void(*const_holder_constructor)(void*,void*)
				, void(*holder_default_constructor)(void*)
				, void(*const_holder_default_constructor)(void*)
				, void(*destructor)(void*)
				, void(*const_holder_destructor)(void*)
				, void(*m_adopt_fun)(void*)
				, int holder_size
				, int holder_alignment);

			// The same for a class without a holder.
			void init(LUABIND_TYPE_INFO type, void(*adopt_fun)(void*), void(*destructor)(void*));

			void add_getter(const char* name, const property_callback& g);

#ifdef LUABIND_NO_ERROR_CHECKING
			void add_setter(
				const char* name
				, const property_callback& s);
#else
			void add_setter(
				const char* name
				, const property_callback& s
				, int (*match)(lua_State*, int)
				, void (*get_sig_ptr)(lua_State*, string_class&));
#endif

			void add_base(const base_desc& b);
			void add_constructor(detail::construct_rep::overload_t&& o);
			void add_constructor(
				int arity
				, detail::construct_rep::overload_t::construct_ptr construct
				, overload_rep_base::match_fun_t match);
			void add_method(const char* name, detail::overload_rep&& o);
			// Adds a method without policies. default_ is the function that Lua
			// calls for the base implementation of a virtual method, or null.
			void add_method(
				const char* name
				, LUABIND_TYPE_INFO const* params
				, int param_count
				, int arity
				, bool is_const
				, overload_rep_base::match_fun_t match
				, lua_callback::invoke_t invoke
				, const void* fn
				, std::size_t fn_size
				, const lua_callback* default_);

#ifndef LUABIND_NO_ERROR_CHECKING
			void add_operator(
				int op_id
				,  int(*func)(lua_State*)
				, int(*matcher)(lua_State*)
				, void(*sig)(lua_State*
				, string_class&)
				, int arity);
#else
			void add_operator(
				int op_id
				,  int(*func)(lua_State*)
				, int(*matcher)(lua_State*)
				, int arity);
#endif

			const char* name() const;

			void add_static_constant(const char* name, int val);
			void add_inner_scope(scope&& s);

		private:
            class_base(class_registration*);

			class_registration* m_registration;
		};
	
		// These add a method without policies to the class T. They name only what
		// depends on the signature: each bound method instantiates them.
		template<typename T, typename R, typename C, typename... Args>
		void add_method(class_base& target, const char* name, R(C::*f)(Args...), const lua_callback* default_)
		{
			LUABIND_TYPE_INFO const params[] = { &typeid(Args)..., nullptr };
			target.add_method(name, params, sizeof...(Args), sizeof...(Args) + 1, false,
				&match_arguments<1, C&, Args...>, get_direct_call<T>(f), &f, detail::stored_callable<decltype(f)>::size, default_);
		}

		template<typename T, typename R, typename C, typename... Args>
		void add_method(class_base& target, const char* name, R(C::*f)(Args...) const, const lua_callback* default_)
		{
			LUABIND_TYPE_INFO const params[] = { &typeid(Args)..., nullptr };
			target.add_method(name, params, sizeof...(Args), sizeof...(Args) + 1, true,
				&match_arguments<1, const C&, Args...>, get_direct_call<T>(f), &f, detail::stored_callable<decltype(f)>::size, default_);
		}

		template<typename T, typename R, typename... Args>
		void add_method(class_base& target, const char* name, R(*f)(Args...), const lua_callback* default_)
		{
			LUABIND_TYPE_INFO const params[] = { &typeid(Args)..., nullptr };
			target.add_method(name, params, sizeof...(Args), sizeof...(Args), false,
				&match_arguments<1, Args...>, get_direct_call<T>(f), &f, detail::stored_callable<decltype(f)>::size, default_);
		}

		// The same for a method with policies.
		template<typename R, typename C, typename... Args, typename... Policies>
		overload_rep make_overload(R(C::*f)(Args...), const policy_cons<Policies...>, overload_rep_base::match_fun_t match)
		{
			LUABIND_TYPE_INFO const params[] = { &typeid(Args)..., nullptr };
			return overload_rep(params, sizeof...(Args), calc_has_arg_v<1, 1, sizeof...(Args), Policies...>, false, match);
		}

		template<typename R, typename C, typename... Args, typename... Policies>
		overload_rep make_overload(R(C::*f)(Args...) const, const policy_cons<Policies...>, overload_rep_base::match_fun_t match)
		{
			LUABIND_TYPE_INFO const params[] = { &typeid(Args)..., nullptr };
			return overload_rep(params, sizeof...(Args), calc_has_arg_v<1, 1, sizeof...(Args), Policies...>, true, match);
		}

		template<typename R, typename... Args, typename... Policies>
		overload_rep make_overload(R(*f)(Args...), const policy_cons<Policies...>, overload_rep_base::match_fun_t match)
		{
			LUABIND_TYPE_INFO const params[] = { &typeid(Args)..., nullptr };
			return overload_rep(params, sizeof...(Args), calc_has_arg_v<0, 1, sizeof...(Args), Policies...>, false, match);
		}

		// Tells how to cast T to its bases. The bases must be registered.
		template<typename T, typename... Bs>
		void add_bases(class_base& target, type<bases<Bs...>>)
		{
			(target.add_base({ LUABIND_TYPEID(Bs), ptr_offset<T, Bs>() }), ...);
		}

        template<typename T, typename W>
        struct adopt_function
		{
		    static void execute(void* p)
            {
			    wrapped_self_t& self = wrap_access::ref(
					*static_cast<W*>(static_cast<T*>(p))
				);

				self.get(self.state());
				self.m_strong_ref.set(self.state());
            }
        };

	} // namespace detail

	// registers a class in the lua environment
	template<typename T, typename... Xs>
	struct class_: detail::class_base 
	{
	    using self_t = class_<T, Xs...>;

        class_(const class_&) = delete;

        class_(class_&& that) noexcept
            : class_base(std::move(that))
        {
        }

        class_& operator= (const class_&) = delete;

        class_& operator= (class_&& that) noexcept
        {
            detail::class_base::operator=(std::move(that));
            return *this;
        }

	private:

        using parameters = detail::class_parameters<T, Xs...>;

	public:

        // WrappedType MUST inherit from T
        using WrappedType = typename parameters::wrapped_t;
        using HeldType = typename parameters::held_t;

		class_(const char* name): class_base(name)
		{
// #ifndef NDEBUG
// 			detail::check_link_compatibility();
// #endif
			if constexpr (std::is_base_of_v<detail::default_back_reference, back_reference<T>>)
				back_reference<T>::has_wrapper = !std::is_same_v<WrappedType, std::in_place_t>;

			void(*adopt_fun)(void*) = nullptr;
			if constexpr (!std::is_same_v<WrappedType, std::in_place_t>)
				adopt_fun = &detail::adopt_function<T, WrappedType>::execute;

			if constexpr (std::is_same_v<HeldType, std::in_place_t>)
				class_base::init(LUABIND_TYPEID(T), adopt_fun, &detail::delete_s<T>::apply);
			else
				class_base::init(LUABIND_TYPEID(T)
					, detail::internal_holder_type<HeldType>::apply()
					, detail::pointee_typeid(
						get_const_holder(static_cast<HeldType*>(nullptr)))
					, detail::internal_holder_extractor<HeldType>::apply(detail::type<T>())
					, detail::internal_const_holder_extractor<HeldType>::apply(detail::type<T>())
					, detail::const_converter<HeldType>::apply(
						luabind::get_const_holder(static_cast<HeldType*>(nullptr)))
					, detail::holder_constructor<HeldType>::apply(detail::type<T>())
					, detail::const_holder_constructor<HeldType>::apply(detail::type<T>())
					, detail::holder_default_constructor<HeldType>::apply(detail::type<T>())
					, detail::const_holder_default_constructor<HeldType>::apply(detail::type<T>())
					, adopt_fun
					, detail::internal_holder_destructor<HeldType>::apply(detail::type<T>())
					, detail::internal_const_holder_destructor<HeldType>::apply(detail::type<T>())
					, detail::internal_holder_size<HeldType>::apply()
					, detail::get_holder_alignment<HeldType>::apply());

			using bases_t = typename parameters::bases_t;
			if constexpr (!detail::is_bases<bases_t>::value)
				detail::add_bases<T>(*this, detail::type<bases<bases_t>>());
			else if constexpr (!std::is_same_v<bases_t, no_bases>)
				detail::add_bases<T>(*this, detail::type<bases_t>());
		}

#ifdef LUABIND_NO_ERROR_CHECKING
		// These do the same as detail::add_method(). Most bindings use them, so
		// they do it with one function less.
		template<typename R, typename C, typename... Args>
		class_&& def(const char* name, R(C::*f)(Args...)) &&
		{
			LUABIND_TYPE_INFO const params[] = { &typeid(Args)..., nullptr };
			class_base::add_method(name, params, sizeof...(Args), sizeof...(Args) + 1, false,
				&detail::match_arguments<1, C&, Args...>,
				&detail::direct_call<std::index_sequence_for<Args...>, R, Args...>::template method<R(C::*)(Args...), detail::most_derived_t<C, T>>,
				&f, detail::stored_callable<decltype(f)>::size, nullptr);
			return static_cast<class_&&>(*this);
		}

		template<typename R, typename C, typename... Args>
		class_&& def(const char* name, R(C::*f)(Args...) const) &&
		{
			LUABIND_TYPE_INFO const params[] = { &typeid(Args)..., nullptr };
			class_base::add_method(name, params, sizeof...(Args), sizeof...(Args) + 1, true,
				&detail::match_arguments<1, const C&, Args...>,
				&detail::direct_call<std::index_sequence_for<Args...>, R, Args...>::template method<R(C::*)(Args...) const, const detail::most_derived_t<C, T>>,
				&f, detail::stored_callable<decltype(f)>::size, nullptr);
			return static_cast<class_&&>(*this);
		}

		template<typename R, typename... Args>
		class_&& def(const char* name, R(*f)(Args...)) &&
		{
			LUABIND_TYPE_INFO const params[] = { &typeid(Args)..., nullptr };
			class_base::add_method(name, params, sizeof...(Args), sizeof...(Args), false,
				&detail::match_arguments<1, Args...>,
				&detail::direct_call<std::index_sequence_for<Args...>, R, Args...>::function,
				&f, detail::stored_callable<decltype(f)>::size, nullptr);
			return static_cast<class_&&>(*this);
		}
#else
		template<typename F>
		class_&& def(const char* name, F f) &&
		{
			return static_cast<class_&&>(*this).def_with_policies(name, f, nullptr, detail::policy_cons<>());
		}
#endif

		// virtual functions
		template<typename F, typename DefaultOrPolicies>
		class_&& def(char const* name, F fn, DefaultOrPolicies default_or_policies) &&
		{
			if constexpr (detail::is_policy_cons<DefaultOrPolicies>::value)
				return static_cast<class_&&>(*this).def_with_policies(name, fn, nullptr, default_or_policies);
			else
			{
				const detail::lua_callback default_callback = detail::make_callback<T>(default_or_policies);
#ifdef LUABIND_NO_ERROR_CHECKING
				detail::add_method<T>(*this, name, fn, &default_callback);
				return static_cast<class_&&>(*this);
#else
				return static_cast<class_&&>(*this).def_with_policies(name, fn, &default_callback, detail::policy_cons<>());
#endif
			}
		}

		template<typename F, typename Default, typename... Policies>
		class_&& def(char const* name, F fn, Default default_, const detail::policy_cons<Policies...> policies) &&
		{
			const detail::lua_callback default_callback = detail::make_callback<T, Policies...>(default_);
			return static_cast<class_&&>(*this).def_with_policies(name, fn, &default_callback, policies);
		}

		template<typename... Ts>
		class_&& def(constructor<Ts...> sig) &&
		{
#ifdef LUABIND_NO_ERROR_CHECKING
			this->add_constructor(
				sizeof...(Ts)
				, &detail::direct_construct<T, WrappedType, std::index_sequence_for<Ts...>, Ts...>::apply
				, &detail::match_constructor_arguments<Ts...>);
			return static_cast<class_&&>(*this);
#else
			return static_cast<class_&&>(*this).def(sig, detail::policy_cons<>());
#endif
		}

		template<typename... Policies, typename... Ts>
		class_&& def(constructor<Ts...> sig, const detail::policy_cons<Policies...> policies) &&
		{
            return std::move(*this).def_constructor(
				std::is_same<WrappedType, std::in_place_t>(), sig, policies
			);
		}

		template<typename Getter>
		class_&& property(const char* name, Getter g) &&
		{
			add_getter(name, {&detail::get_caller<T, Getter>::apply, &g, detail::stored_callable<decltype(g)>::size});
            return std::move(*this);
		}

		template<typename Getter, typename MaybeSetter>
		class_&& property(const char* name, Getter g, MaybeSetter s) &&
		{
			return std::move(*this).property_impl(name, g, s, detail::is_policy_cons<MaybeSetter>());
		}

		template<typename Getter, typename Setter, typename... GetPolicies>
		class_&& property(const char* name, Getter g, Setter s, const detail::policy_cons<GetPolicies...>) &&
		{
			add_getter(name, {&detail::get_caller<T, Getter, GetPolicies...>::apply, &g, detail::stored_callable<decltype(g)>::size});
#ifndef LUABIND_NO_ERROR_CHECKING
			add_setter(
				name
				, {&detail::set_caller<T, Setter>::apply, &s, detail::stored_callable<decltype(s)>::size}
				, detail::gen_set_matcher(static_cast<Setter>(nullptr))
				, &detail::get_member_signature<Setter>::apply);
#else
			add_setter(name, {&detail::set_caller<T, Setter>::apply, &s, detail::stored_callable<decltype(s)>::size});
#endif
			return std::move(*this);
		}

		template<typename Getter, typename Setter, typename... GetPolicies, typename... SetPolicies>
		class_&& property(const char* name, Getter g, Setter s,
                          const detail::policy_cons<GetPolicies...>,
                          const detail::policy_cons<SetPolicies...> set_policies) &&
		{
			add_getter(name, {&detail::get_caller<T, Getter, GetPolicies...>::apply, &g, detail::stored_callable<decltype(g)>::size});
#ifndef LUABIND_NO_ERROR_CHECKING
			add_setter(
				name
				, {&detail::set_caller<T, Setter, SetPolicies...>::apply, &s, detail::stored_callable<decltype(s)>::size}
				, detail::gen_set_matcher(static_cast<Setter>(nullptr), set_policies)
				, &detail::get_member_signature<Setter>::apply);
#else
			add_setter(name, {&detail::set_caller<T, Setter, SetPolicies...>::apply, &s, detail::stored_callable<decltype(s)>::size});
#endif
			return std::move(*this);
		}

		template<typename D>
		class_&& def_readonly(const char* name, D T::*member_ptr) &&
		{
			add_getter(name, {&detail::auto_get<T,D>::apply, &member_ptr, detail::stored_callable<decltype(member_ptr)>::size});
			return std::move(*this);
		}

		template<typename D, typename... Policies>
		class_&& def_readonly(const char* name, D T::*member_ptr, const detail::policy_cons<Policies...>) &&
		{
			add_getter(name, {&detail::auto_get<T, D, Policies...>::apply, &member_ptr, detail::stored_callable<decltype(member_ptr)>::size});
            return std::move(*this);
		}

		template<typename D>
		class_&& def_readwrite(const char* name, D T::*member_ptr) &&
		{
			add_getter(name, {&detail::auto_get<T, D>::apply, &member_ptr, detail::stored_callable<decltype(member_ptr)>::size});
#ifndef LUABIND_NO_ERROR_CHECKING
			add_setter(
				name
				, {&detail::auto_set<T, D>::apply, &member_ptr, detail::stored_callable<decltype(member_ptr)>::size}
				, &detail::set_matcher<D>::apply
				, &detail::get_setter_signature<D>::apply);
#else
			add_setter(name, {&detail::auto_set<T, D>::apply, &member_ptr, detail::stored_callable<decltype(member_ptr)>::size});
#endif
            return std::move(*this);
		}

		template<typename D, typename... GetPolicies>
		class_&& def_readwrite(const char* name, D T::*member_ptr, const detail::policy_cons<GetPolicies...>) &&
		{
			add_getter(name, {&detail::auto_get<T, D, GetPolicies...>::apply, &member_ptr, detail::stored_callable<decltype(member_ptr)>::size});
#ifndef LUABIND_NO_ERROR_CHECKING
			add_setter(
				name
				, {&detail::auto_set<T, D>::apply, &member_ptr, detail::stored_callable<decltype(member_ptr)>::size}
				, &detail::set_matcher<D>::apply
				, &detail::get_setter_signature<D>::apply);
#else
			add_setter(name, {&detail::auto_set<T, D>::apply, &member_ptr, detail::stored_callable<decltype(member_ptr)>::size});
#endif
            return std::move(*this);
		}

		template<typename D, typename... GetPolicies, typename... SetPolicies>
		class_&& def_readwrite(const char* name, D T::*member_ptr, const detail::policy_cons<GetPolicies...>, const detail::policy_cons<SetPolicies...>) &&
		{
			add_getter(name, {&detail::auto_get<T, D, GetPolicies...>::apply, &member_ptr, detail::stored_callable<decltype(member_ptr)>::size});
#ifndef LUABIND_NO_ERROR_CHECKING
			add_setter(
				name
				, {&detail::auto_set<T, D, SetPolicies...>::apply, &member_ptr, detail::stored_callable<decltype(member_ptr)>::size}
				, &detail::set_matcher<D, SetPolicies...>::apply
				, &detail::get_setter_signature<D>::apply);
#else
			add_setter(name, {&detail::auto_set<T, D, SetPolicies...>::apply, &member_ptr, detail::stored_callable<decltype(member_ptr)>::size});
#endif
            return std::move(*this);
		}

		template<typename Derived, typename... Policies>
		class_&& def(detail::operator_<Derived>, const detail::policy_cons<Policies...> policies) &&
		{
			return std::move(*this).def(
				Derived::name()
			  , &Derived::template apply<T, Policies...>::execute
			  , raw<1>() + policies
			);
		}

		template<typename Derived>
		class_&& def(detail::operator_<Derived>) &&
		{
			return std::move(*this).def(
				Derived::name()
			  , &Derived::template apply<T>::execute
			  , raw<1>()
			);
		}

		detail::enum_maker<self_t> enum_(const char*) &&
		{
			return detail::enum_maker<self_t>(std::move(*this));
		}
		
		detail::static_scope<self_t> scope() &&
		{
            return detail::static_scope<self_t>(std::move(*this));
		}
		
	private:
		template<typename Getter, typename... GetPolicies>
		class_&& property_impl(const char* name,
									 Getter g,
									 const detail::policy_cons<GetPolicies...>,
									 std::true_type /*is policy_cons*/) &&
		{
			add_getter(name, {&detail::get_caller<T, Getter, GetPolicies...>::apply, &g, detail::stored_callable<decltype(g)>::size});
			return std::move(*this);
		}

		template<typename Getter, typename Setter>
		class_&& property_impl(const char* name,
									 Getter g,
									 Setter s,
									 std::false_type /*is policy_cons*/) &&
		{
			add_getter(name, {&detail::get_caller<T, Getter>::apply, &g, detail::stored_callable<decltype(g)>::size});
#ifndef LUABIND_NO_ERROR_CHECKING
			add_setter(
				name
				, {&detail::set_caller<T, Setter>::apply, &s, detail::stored_callable<decltype(s)>::size}
				, detail::gen_set_matcher(static_cast<Setter>(nullptr), detail::policy_cons<>())
				, &detail::get_member_signature<Setter>::apply);
#else
			add_setter(name, {&detail::set_caller<T, Setter>::apply, &s, detail::stored_callable<decltype(s)>::size});
#endif
			return std::move(*this);
		}

		// default_ is the default implementation of a virtual function, or null
		template<typename F, typename... Policies>
		class_&& def_with_policies(char const* name, F fn, const detail::lua_callback* default_, const detail::policy_cons<Policies...> policies) &&
		{
			detail::overload_rep o = detail::make_overload(fn, policies, &detail::mem_fn_matcher<F, T, Policies...>::apply);
			o.set_fun(detail::make_callback<T, Policies...>(fn));
			if (default_)
				o.set_fun_static(*default_);

#ifndef LUABIND_NO_ERROR_CHECKING
			o.set_sig_fun(&detail::get_member_signature<F>::apply);
#endif
			this->add_method(name, std::move(o));
			return std::move(*this);
		}

        template<typename... Policies, typename... Ts>
		class_&& def_constructor(
			std::true_type /* HasWrapper */
          , constructor<Ts...>
          , detail::policy_cons<Policies...>) &&
        {	
			detail::construct_rep::overload_t o;

			o.set_constructor(&detail::construct_class<T, Policies...>::template apply<Ts...>);
			o.set_match_fun(&detail::constructor_match<2, Ts...>::template apply<Policies...>);

#ifndef LUABIND_NO_ERROR_CHECKING
			o.set_sig_fun(&detail::get_signature<Ts...>::apply);
#endif
			o.set_arity(detail::calc_arity<sizeof...(Ts)>::template apply<Policies...>());
			this->add_constructor(std::move(o));
            return std::move(*this);
        }

        template<typename... Policies, typename... Ts>
		class_&& def_constructor(
			std::false_type /* !HasWrapper */
          , constructor<Ts...>
          , detail::policy_cons<Policies...>) &&
		{
			detail::construct_rep::overload_t o;

			o.set_constructor(&detail::construct_wrapped_class<T, WrappedType, Policies...>::template apply<Ts...>);
			o.set_match_fun(&detail::constructor_match<2, Ts...>::template apply<Ts...>);

#ifndef LUABIND_NO_ERROR_CHECKING
			o.set_sig_fun(&detail::get_signature<Ts...>::apply);
#endif
			o.set_arity(detail::calc_arity<sizeof...(Ts)>::template apply<Policies...>());
			this->add_constructor(std::move(o));
            return std::move(*this);
        }

	};

#ifdef XR_MODULE_UNIT
	inline namespace unnamed {
#else
	namespace 
	{
#endif
		inline detail::policy_cons<detail::pure_virtual_tag> pure_virtual;
	}
}

#ifdef _MSC_VER
#pragma warning(pop)
#endif
