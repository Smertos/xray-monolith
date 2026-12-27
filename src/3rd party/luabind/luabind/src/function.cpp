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
#include "luabind_api.h"
#include <luabind/lua_include.hpp>
#include <luabind/config.hpp>
#include <luabind/luabind.hpp>
#include <luabind/detail/find_best_match.hpp>

namespace luabind { namespace detail { namespace free_functions {

    void function_rep::add_overload(overload_rep const& o)
    {
        vector_class<overload_rep>::iterator i = std::find(
            m_overloads.begin(), m_overloads.end(), o);

        // if the overload already exists, overwrite the existing function
        if (i != m_overloads.end())
            *i = o;
        else
            m_overloads.push_back(o);
    }

    int function_dispatcher(lua_State* L)
    {
        function_rep* rep = static_cast<function_rep*>(
            lua_touserdata(L, lua_upvalueindex(1))
        );

        bool ambiguous = false;
        int min_match = std::numeric_limits<int>::max();
        int match_index = -1;
        bool ret;

#ifdef LUABIND_NO_ERROR_CHECKING
        if (rep->overloads().size() == 1)
        {
            match_index = 0;
        }
        else
        {
#endif
            int num_params = lua_gettop(L);
            ret = find_best_match(
                L
              , &rep->overloads().front()
              , (int)rep->overloads().size()
              , sizeof(overload_rep)
              , ambiguous
              , min_match
              , match_index
              , num_params
            );
#ifdef LUABIND_NO_ERROR_CHECKING
            if (!ret)
            {
                lua_pushfstring(L, "no overload of '%s' matched the arguments", rep->name());
                return raise_unmatched_call(L);
            }
        }
#else
        if (!ret)
        {
            // this bock is needed to make sure the string_class is destructed
            {
                string_class msg = "no match for function call '";
                msg += rep->name();
                msg += "' with the parameters (";
                msg += stack_content_by_name(L, 1);
                msg += ")\ncandidates are:\n";

                msg += get_overload_signatures(
                    L
                  , rep->overloads().begin()
                  , rep->overloads().end()
                  , rep->name()
                );
                
                // log the callstack
                luabind::object debug_space = luabind::get_globals(L)["debug"];
                luabind::object traceback = debug_space["traceback"];
                string_class tracebackstr = luabind::call_function<string_class>(traceback);
                msg += "\n traceback: \n";
                msg += tracebackstr;

                lua_pushstring(L, msg.c_str());
            }

            lua_error(L);
        }

        if (ambiguous)
        {
            // this bock is needed to make sure the string_class is destructed
            {
                string_class msg = "call of overloaded function '";
                msg += rep->name();
                msg += "(";
                msg += stack_content_by_name(L, 1);
                msg += ") is ambiguous\nnone of the overloads "
                       "have a best conversion:";

                vector_class<overload_rep_base const*> candidates;
                find_exact_match(
                    L
                  , &rep->overloads().front()
                  , (int)rep->overloads().size()
                  , sizeof(overload_rep)
                  , min_match
                  , num_params
                  , candidates
                );

                msg += get_overload_signatures_candidates(
                    L
                  , candidates.begin()
                  , candidates.end()
                  , rep->name()
                );

                lua_pushstring(L, msg.c_str());
            }
            lua_error(L);
        }
#endif
        overload_rep const& ov_rep = rep->overloads()[match_index];

#ifndef LUABIND_NO_EXCEPTIONS
        try
        {
#endif
            return ov_rep.call(L);
#ifndef LUABIND_NO_EXCEPTIONS
        }
        catch(const luabind::error&)
        {
        }
        catch(const std::exception& e)
        {
            lua_pushstring(L, e.what());
        }
        catch (const char* s)
        {
            lua_pushstring(L, s);
        }
        catch(...)
        {
            string_class msg = rep->name();
            msg += "() threw an exception";
            lua_pushstring(L, msg.c_str());
        }
        // we can only reach this line if an exception was thrown
        lua_error(L);
        return 0; // will never be reached
#endif
    }

    
}}} // namespace luabind::detail::free_functions

namespace luabind { namespace detail {

    void function_registration::register_(lua_State* L) const
    {
        lua_pushstring(L, m_name);
        lua_gettable(L, -2);

        free_functions::function_rep* rep = nullptr;
        if (lua_iscfunction(L, -1))
        {
            if (lua_getupvalue(L, -1, 2) != nullptr)
            {
                // check the magic number that identifies luabind's functions
                if (lua_touserdata(L, -1) == (void*)0x1337)
                {
                    if (lua_getupvalue(L, -2, 1) != 0)
                    {
                        rep = static_cast<free_functions::function_rep*>(lua_touserdata(L, -1));
                        lua_pop(L, 1);
                    }
                }
                lua_pop(L, 1);
            }
        }
        lua_pop(L, 1);

        if (rep == nullptr)
        {
            lua_pushstring(L, m_name);
            // create a new function_rep
            rep = static_cast<free_functions::function_rep*>(lua_newuserdata(L, sizeof(free_functions::function_rep)));
            new(rep) free_functions::function_rep(m_name);

            // STORE IN REGISTRY
            lua_pushvalue(L, -1);
            ref(L);

            class_registry* r = class_registry::get_registry(L);
            assert(r && "you must call luabind::open() prior to any function registrations");
            getref(L, r->lua_function());
            const int ret = lua_setmetatable(L, -2);
            (void)ret;
            assert(ret != 0);

            // this is just a magic number to identify functions that luabind created
            lua_pushlightuserdata(L, (void*)0x1337);

            lua_pushcclosure(L, &free_functions::function_dispatcher, 2);
            lua_settable(L, -3);
        }

        rep->add_overload(m_overload);
    }

    scope make_function(
        const char* name
        , LUABIND_TYPE_INFO const* params
        , int param_count
        , overload_rep_base::match_fun_t match
        , lua_callback::invoke_t invoke
        , const void* fn
        , std::size_t fn_size)
    {
        return scope(luabind_new<function_registration>(name,
            free_functions::overload_rep(params, param_count, param_count, match, lua_callback(invoke, fn, fn_size))));
    }

}} // namespace luabind::detail
