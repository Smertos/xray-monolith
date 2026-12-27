#pragma once

#include <luabind/detail/policy.hpp>

namespace luabind { namespace detail {

// First plus the number of parameters from Offset to Offset + Count - 1 that
// take an argument on the Lua stack.
template <int First, int Offset, int Count, typename... Policies>
struct calc_has_arg : calc_has_arg<First + (find_conversion_policy<Offset, Policies...>::type::has_arg ? 1 : 0), Offset + 1, Count - 1, Policies...>
{
};

template <int First, int Offset, typename... Policies>
struct calc_has_arg<First, Offset, 0, Policies...> : std::integral_constant<int, First>
{
};

template <int First, int Offset, int Count, typename... Policies>
inline constexpr int calc_has_arg_v = calc_has_arg<First, Offset, Count, Policies...>::value;

}}
