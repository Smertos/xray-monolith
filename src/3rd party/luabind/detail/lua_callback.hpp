#pragma once

#include <luabind/lua_include.hpp>

#include <cassert>
#include <cstddef>
#include <cstring>
#include <type_traits>

namespace luabind::detail
{
	// MSVC needs up to 24 bytes for a pointer to a member function.
	inline constexpr std::size_t callable_storage_size = 24;

	// The size of a callable of type F, after a check that bound_callback can
	// store it. Use this where the type is known: bound_callback sees only bytes.
	template <typename F>
	struct stored_callable
	{
		static_assert(sizeof(F) <= callable_storage_size, "the callable is too large for bound_callback");
		static_assert(alignof(F) <= alignof(void*), "the callable needs a stricter alignment than bound_callback has");
		static_assert(std::is_trivially_copyable_v<F>, "bound_callback copies the bytes of the callable");
		static constexpr std::size_t size = sizeof(F);
	};

	// Stores a function pointer, a member function pointer or a data member
	// pointer, and the function that calls it.
	//
	// std::function costs three more functions per bound type to compile. This
	// class needs only the calling function, which every bound type has anyway.
	template <typename... Extra>
	class bound_callback
	{
	public:
		using invoke_t = int (*)(const void* fn, lua_State*, Extra...);

		bound_callback() = default;

		// Copies the pointer of the given size at fn.
		bound_callback(invoke_t invoke, const void* fn, std::size_t size) : m_invoke(invoke)
		{
			assert(size <= sizeof(m_storage));
			std::memcpy(m_storage, fn, size);
		}

		int operator()(lua_State* L, Extra... extra) const { return m_invoke(m_storage, L, extra...); }
		explicit operator bool() const { return m_invoke != nullptr; }

	private:
		alignas(void*) std::byte m_storage[callable_storage_size] = {};
		invoke_t m_invoke = nullptr;
	};

	using lua_callback = bound_callback<>;
	// The last argument is the offset from the object to the class that
	// defines the property.
	using property_callback = bound_callback<std::ptrdiff_t>;
} // namespace luabind::detail
