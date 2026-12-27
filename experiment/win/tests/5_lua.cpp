#include <cstdio>
#include <stdexcept>
#include <string>
extern "C" {
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
}
extern "C" { extern void* g_heap; extern char g_heapMap[]; }
static int dt; struct D { ~D() { ++dt; } };
static int c_add(lua_State* L) { lua_pushnumber(L, luaL_checknumber(L, 1) + luaL_checknumber(L, 2)); return 1; }
static int c_err(lua_State* L) { return luaL_error(L, "from C %d", 42); }
static int c_err_dtor(lua_State* L) { D d; return luaL_error(L, "through C++ frame"); }
static int c_throw(lua_State*) { throw std::runtime_error("cpp"); }
static int c_throw_dtor(lua_State*) { D d; throw std::runtime_error("cpp"); }
static int c_nested(lua_State* L) { try { lua_getglobal(L, "error"); lua_pushstring(L, "inner"); if (lua_pcall(L, 1, 0, 0)) throw std::runtime_error(lua_tostring(L, -1)); } catch (std::exception const& e) { lua_pushstring(L, e.what()); return 1; } return 0; }
int main(int argc, char** argv) {
  setvbuf(stdout, nullptr, _IONBF, 0); int only = argc > 1 ? atoi(argv[1]) : 0; lua_State* L = luaL_newstate(); if (L) luaL_openlibs(L);
if (only == 99) { // low 2 GB check: one start, one line; LuaJIT 2.0 reserves its whole 512 MB pool below 2 GB
    if (!L) { std::printf("NOSTATE heap=%p\n", g_heap); return 3; }
    int r = luaL_dostring(L, "local t={} for i=1,200 do t[i]=string.rep(string.char(i),1024*1024) end local s=0 for i=1,200 do s=s+#t[i] end assert(s==200*1024*1024) for i=1,300 do local ok,e=pcall(error,'x') assert(not ok) end");
    std::printf("heap=%p low=%d rc=%d %s\n", g_heap, (unsigned long long)g_heap + 0x20000000ull <= 0x80000000ull && g_heap, r, r ? lua_tostring(L, -1) : ""); return r ? 4 : 0; }
#define R(f) lua_register(L, #f, f)
  R(c_add); R(c_err); R(c_err_dtor); R(c_throw); R(c_throw_dtor); R(c_nested);
  static char const* t[] = {
    "print('version', jit.version, jit.os, jit.arch, jit.status())",
    "local s=0 for i=1,3e7 do s=s+i%7 end print('jit loop',s, c_add(2,3)) for i=1,1000 do s=c_add(s,1) end print(s)",
    "print('lua error', pcall(error,{}) ) print('C error', pcall(c_err))",
    "local t0=os.clock() for i=1,20000 do local ok,e=pcall(c_err) assert(not ok and e:find('42')) end print('20000 C errors ok, us each:', (os.clock()-t0)*50)",
    "local co=coroutine.wrap(function(a) local b=coroutine.yield(a+1) error('in co '..b) end) print('co',co(1)) print(pcall(co,5))",
    "print('nested C++ catch around pcall', c_nested())",
    "local ffi=require'ffi' ffi.cdef[[void qsort(void*,size_t,size_t,int(*)(const int*,const int*)); unsigned GetCurrentProcessId(void);]] local a=ffi.new('int[5]',5,3,9,1,7) ffi.load'ucrtbase'.qsort(a,5,4,function(x,y) return x[0]-y[0] end) print('ffi callback',a[0],a[1],a[2],a[3],a[4], ffi.C.GetCurrentProcessId()>0)",
    "print('lua error over C++ dtor frame', pcall(c_err_dtor))",
    "print('C++ throw caught by pcall', pcall(c_throw))",
    "print('C++ throw over dtor frame', pcall(c_throw_dtor))"};
  for (int i = 0; i < 10; ++i) { if (only ? i + 1 != only : i >= 8) continue; dt = 0; int r = luaL_dostring(L, t[i]); std::printf("[%d] rc=%d %s dtors=%d\n", i + 1, r, r ? lua_tostring(L, -1) : "", dt); }
  lua_close(L); return 0;
}
