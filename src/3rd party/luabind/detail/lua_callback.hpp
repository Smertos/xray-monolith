#pragma once

#include <luabind/lua_include.hpp>

#include <cassert>
#include <cstddef>
#include <cstring>

namespace luabind::detail
{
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
		// MSVC needs up to 24 bytes for a pointer to a member function.
		alignas(void*) std::byte m_storage[24] = {};
		invoke_t m_invoke = nullptr;
	};

	using lua_callback = bound_callback<>;
	// The last argument is the offset from the object to the class that
	// defines the property.
	using property_callback = bound_callback<std::ptrdiff_t>;
} // namespace luabind::detail
