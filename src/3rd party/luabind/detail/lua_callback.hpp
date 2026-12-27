#pragma once

#include <cstddef>
#include <new>
#include <type_traits>

struct lua_State;

namespace luabind::detail
{
	// Calls a small function object, such as one that holds a pointer to a
	// member function. Each bound method makes its own function object type, so
	// std::function costs three more functions per method to compile. This class
	// needs one.
	class lua_callback
	{
	public:
		lua_callback() = default;

		template <typename Fn, typename = std::enable_if_t<!std::is_same_v<Fn, lua_callback>>>
		lua_callback(const Fn& fn) : m_invoke(&invoke<Fn>)
		{
			static_assert(std::is_trivially_copyable_v<Fn>);
			static_assert(std::is_trivially_destructible_v<Fn>);
			static_assert(sizeof(Fn) <= sizeof(m_storage));
			static_assert(alignof(Fn) <= alignof(void*));
			::new (static_cast<void*>(m_storage)) Fn(fn);
		}

		int operator()(lua_State* L) const { return m_invoke(m_storage, L); }
		explicit operator bool() const { return m_invoke != nullptr; }

	private:
		template <typename Fn>
		static int invoke(const void* fn, lua_State* L)
		{
			return (*static_cast<const Fn*>(fn))(L);
		}

		// MSVC needs up to 24 bytes for a pointer to a member function.
		alignas(void*) std::byte m_storage[24] = {};
		int (*m_invoke)(const void*, lua_State*) = nullptr;
	};
} // namespace luabind::detail
