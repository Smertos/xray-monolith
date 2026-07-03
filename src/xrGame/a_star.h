////////////////////////////////////////////////////////////////////////////
//	Module 		: a_star.h
//	Created 	: 21.03.2002
//  Modified 	: 02.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Implementation of the A* (a-star) algorithm
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "vertex_path.h"
#include "data_storage_constructor.h"
#include "dijkstra.h"

namespace AStar
	{
		template <
			typename dist_type_,
			template <typename _T> class T1
		>
		struct _Vertex
	{
			template <typename T2>
			struct _vertex : public T1<T2>
			{
				typedef dist_type_ _dist_type;

			_dist_type _g;
			_dist_type _h;

			IC _dist_type& g()
			{
				return (_g);
			}

			IC _dist_type& h()
			{
				return (_h);
			}
		};
	};
}

template <
		typename dist_type_arg_,
	typename _priority_queue,
	typename _vertex_manager,
	typename _vertex_allocator,
	bool euclidian_heuristics = true,
	typename _data_storage_base = CVertexPath<euclidian_heuristics>,
	template <typename _T> class _vertex = CEmptyClassTemplate,
	template <
		typename _1,
		typename _2
	>
	class _builder_allocator_constructor = CBuilderAllocatorConstructor,
	template <
		typename _1,
			typename _2,
			typename _3,
			template <
				typename manager_constructor_arg1_,
				typename manager_constructor_arg2_
			>
			class manager_constructor_arg4_
		>
		class _manager_builder_allocator_constructor = CManagerBuilderAllocatorConstructor,
		template <
			typename _algorithm,
			typename _manager,
			typename _builder,
			typename _allocator,
			template <typename data_vertex_arg_> class data_vertex_,
			template <
				typename data_builder_arg1_,
				typename data_builder_arg2_
			>
			class data_builder_allocator_constructor_ = CBuilderAllocatorConstructor,
			template <
				typename data_manager_arg1_,
				typename data_manager_arg2_,
				typename data_manager_arg3_,
				template <
					typename data_manager_inner_arg1_,
					typename data_manager_inner_arg2_
				>
				class data_manager_arg4_
			>
			class data_manager_builder_allocator_constructor_ = CManagerBuilderAllocatorConstructor
		>
	class _data_storage_constructor = CDataStorageConstructor,
	typename _iteration_type = u32
>
class CAStar : public CDijkstra<
			dist_type_arg_,
		_priority_queue,
		_vertex_manager,
		_vertex_allocator,
		euclidian_heuristics,
		_data_storage_base,
			AStar::_Vertex<dist_type_arg_, _vertex>::template _vertex,
		_builder_allocator_constructor,
		_manager_builder_allocator_constructor,
		_data_storage_constructor,
		_iteration_type
	>
{
protected:
	typedef CDijkstra<
			dist_type_arg_,
		_priority_queue,
		_vertex_manager,
		_vertex_allocator,
		euclidian_heuristics,
		_data_storage_base,
			AStar::_Vertex<dist_type_arg_, _vertex>::template _vertex,
		_builder_allocator_constructor,
		_manager_builder_allocator_constructor,
		_data_storage_constructor,
		_iteration_type
	> inherited;
	typedef typename inherited::CGraphVertex CGraphVertex;
	typedef typename CGraphVertex::_dist_type _dist_type;
	typedef typename CGraphVertex::_index_type _index_type;

protected:
	template <typename _PathManager>
	IC void initialize(_PathManager& path_manager);
	template <typename _PathManager>
	IC bool step(_PathManager& path_manager);

public:
	IC CAStar(const u32 max_vertex_count);
	virtual ~CAStar();
	template <typename _PathManager>
	IC bool find(_PathManager& path_manager);
};

#include "a_star_inline.h"
