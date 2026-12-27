////////////////////////////////////////////////////////////////////////////
//	Module 		: luabind_delete.h
//	Created 	: 24.06.2005
//  Modified 	: 20.05.2008
//	Author		: Dmitriy Iassenev
//	Description : luabind delete
////////////////////////////////////////////////////////////////////////////

#pragma once

#include <type_traits>


namespace luabind 
{
	template <typename T>
	inline void luabind_delete(T *&pointer)
	{
		if (!pointer)
			return;
		void* allocation;
		if constexpr (std::is_polymorphic_v<T>)
			allocation = dynamic_cast<void*>(pointer);
		else
			allocation = pointer;
		pointer->~T();
		call_allocator(allocation, 0);
		pointer = 0;
	}
} // namespace luabind
