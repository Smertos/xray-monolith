module;
#include "xrModules.h"
export module xr.third.lua;
import std.compat;
export extern "C++"
{
#include "3rd party/luajit-2/src/lua.hpp"
#include "3rd party/luabind/luabind.hpp"
#include "3rd party/luabind/object.hpp"
#include "3rd party/luabind/functor.hpp"
#include "3rd party/luabind/operator.hpp"
#include "3rd party/luabind/adopt_policy.hpp"
#include "3rd party/luabind/return_reference_to_policy.hpp"
#include "3rd party/luabind/out_value_policy.hpp"
#include "3rd party/luabind/iterator_policy.hpp"
#include "3rd party/luabind/error.hpp"
#include "3rd party/luabind/wrapper_base.hpp"
#include "3rd party/luabind/iterator_pair_policy.hpp"
}
