#pragma once
// Macros that a module cannot export. Generated from the headers that define them.
#define LUA_REGISTRYINDEX (-10000)
#define LUA_TUSERDATA 7
#define LUA_JITLIBNAME "jit"
#define LUA_ERRSYNTAX 3
#define LUA_LOADLIBNAME "package"
#define LUA_TABLIBNAME "table"
#define LUA_STRLIBNAME "string"
#define LUA_FFILIBNAME "ffi"
#define lua_pushliteral(L,s) lua_pushlstring(L, "" s, (sizeof(s)/sizeof(char))-1)
#define LUA_ERRERR 5
#define LUA_DBLIBNAME "debug"
#define LUA_OSLIBNAME "os"
#define LUA_BITLIBNAME "bit"
#define LUA_IOLIBNAME "io"
#define LUA_ERRFILE (LUA_ERRERR+1)
#define LUA_MATHLIBNAME "math"
#define LUA_YIELD 1
#define LUA_ERRMEM 4
#define lua_isfunction(L,n) (lua_type(L, (n)) == LUA_TFUNCTION)
#define LUA_TFUNCTION 6
#define LUA_TBOOLEAN 1
#define lua_isnil(L,n) (lua_type(L, (n)) == LUA_TNIL)
#define LUA_TNIL 0
#define LUABIND_NO_ERROR_CHECKING 
#define LUA_TNUMBER 3
#define LUA_TSTRING 4
#define LUA_GCCOUNT 3
#define lua_istable(L,n) (lua_type(L, (n)) == LUA_TTABLE)
#define LUA_TTABLE 5
#define LUA_MASKCALL (1 << LUA_HOOKCALL)
#define LUA_HOOKCALL 0
#define LUAJIT_MODE_OFF 0x0000
#define LUABIND_TYPE_INFO const type_info*
#define LUA_GLOBALSINDEX (-10002)
#define LUA_MASKRET (1 << LUA_HOOKRET)
#define LUA_HOOKRET 1
#define lua_pushcfunction(L,f) lua_pushcclosure(L, (f), 0)
#define luaL_getmetatable(L,n) (lua_getfield(L, LUA_REGISTRYINDEX, (n)))
#define LUA_MASKLINE (1 << LUA_HOOKLINE)
#define LUA_HOOKLINE 2
#define LUA_GCSTOP 0
#define LUA_GCRESTART 1
#define lua_getglobal(L,s) lua_getfield(L, LUA_GLOBALSINDEX, (s))
#define luaL_checkstring(L,n) (luaL_checklstring(L, (n), NULL))
#define lua_newtable(L) lua_createtable(L, 0, 0)
#define lua_pop(L,n) lua_settop(L, -(n)-1)
#define lua_setglobal(L,s) lua_setfield(L, LUA_GLOBALSINDEX, (s))
#define luaL_dostring(L,s) (luaL_loadstring(L, s) || lua_pcall(L, 0, LUA_MULTRET, 0))
#define LUA_MULTRET (-1)
#define lua_tostring(L,i) lua_tolstring(L, (i), NULL)
#define lua_register(L,n,f) (lua_pushcfunction(L, (f)), lua_setglobal(L, (n)))
#define LUA_HOOKTAILRET 4
#define LUA_HOOKCOUNT 3
#define LUA_GCSTEP 5
#define LUA_GCCOLLECT 2
#define LUA_ERRRUN 2
