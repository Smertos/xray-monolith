#!/usr/bin/env python3
"""apply-engine.py REPO : throwaway engine-tree patch for the prototype."""
import sys,re; R=sys.argv[1]+"/"
def sub(f,*prs):
    t=open(R+f,encoding="utf-8",errors="surrogateescape").read(); o=t
    for a,b in prs:
        if b in t: continue
        assert a in t,(f,a); t=t.replace(a,b)
    if t!=o: open(R+f,"w",encoding="utf-8",errors="surrogateescape").write(t); print("patched",f)
sub("src/3rd party/crypto/openssl/openssl/opensslconf.h",("#ifndef OPENSSL_SYSNAME_WIN32","#if 0 /* xw */"))
open(R+"src/3rd party/crypto/xw_rand.c","w").write('#include <openssl/rand.h>\n#include <stdlib.h>\nint RAND_poll(void) { unsigned v; int i; for (i = 0; i < 16; ++i) { if (rand_s(&v)) return 0; RAND_add(&v, sizeof v, sizeof v); } return 1; }\n')
sub("src/3rd party/crypto/CMakeLists.txt",("add_library(crypto STATIC","if(XW_WINDOWS)\n    list(FILTER crypto_sources EXCLUDE REGEX \"rand_win\")\n    list(APPEND crypto_sources \"${CMAKE_CURRENT_SOURCE_DIR}/xw_rand.c\")\nendif()\nadd_library(crypto STATIC"))
sub("src/3rd party/lua-extensions/CMakeLists.txt",("if(NOT WIN32)","if(NOT WIN32 AND NOT XW_WINDOWS)"),("add_library(lua_extensions STATIC ${lua_extensions_sources})","add_library(lua_extensions STATIC ${lua_extensions_sources})\nif(XW_WINDOWS)\n    file(GLOB _xw_win_c \"${CMAKE_CURRENT_SOURCE_DIR}/luasocket/*.c\")\n    set_source_files_properties(${_xw_win_c} \"${CMAKE_CURRENT_SOURCE_DIR}/lfs.c\" PROPERTIES COMPILE_OPTIONS \"-D_WIN32\")\nendif()"))
f="src/Layers/xrRenderPC_R5/CMakeLists.txt"; t=open(R+f).read()
if "xw_extra" not in t: open(R+f,"a").write('\nif(XW_WINDOWS)\n    set_source_files_properties(R5VulkanCore.cpp PROPERTIES COMPILE_OPTIONS "-include;xw_extra.h")\nendif()\n')
f="src/3rd party/optick/CMakeLists.txt"; t=open(R+f).read()
if "EXCLUDE_FROM_ALL" not in t: open(R+f,"a").write('\nset_target_properties(OptickCore PROPERTIES EXCLUDE_FROM_ALL TRUE)\n')
f="src/3rd party/imgui/CMakeLists.txt"; t=open(R+f).read()
if "XW_WINDOWS" not in t: open(R+f,"a").write("\nif(XW_WINDOWS)\n    target_compile_definitions(imgui PUBLIC IMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS)\nendif()\n")
f="src/3rd party/lua-extensions/CMakeLists.txt"; t=open(R+f).read()
if "EXCLUDE REGEX \"usocket" not in t: open(R+f,"w").write(t.replace("add_library(lua_extensions STATIC","if(XW_WINDOWS)\n    list(FILTER lua_extensions_sources EXCLUDE REGEX \"usocket\")\nendif()\nadd_library(lua_extensions STATIC",1))
# --- C++ conformance: accepted by GCC/libstdc++, rejected by clang/libc++. Not Windows specific.
sub("src/xrGame/xr_level_controller.h",("m_bindConsoleCmds.contains(dik)","m_bindConsoleCmds.count(dik) != 0"))
# --- Windows file semantics on the portable path: keys are case-insensitive, paths have drives
sub("src/xrCore/LocatorAPI.cpp",("static void canonicalize_locator_key(char* path)\n{\n#if defined(_WIN32)","static void canonicalize_locator_key(char* path)\n{\n#if defined(_WIN32) || defined(XW_WINDOWS)"))
for f in ("src/xrCore/LocatorAPI.cpp","src/xrCore/LocatorAPI_defs.cpp"):
    t=open(R+f,encoding="utf-8",errors="surrogateescape",newline="").read(); n=re.sub(r"#if defined\(_WIN32\)(\r?\n\s*(?:xr_)?strlwr)",r"#if defined(_WIN32) || defined(XW_WINDOWS)\1",t)
    if n!=t: open(R+f,"w",encoding="utf-8",errors="surrogateescape",newline="").write(n); print("patched",f)
f="src/3rd party/lua-extensions/CMakeLists.txt"; t=open(R+f).read()
if "xw_lfs" not in t: open(R+f,"w").write(t.replace('set_source_files_properties(${_xw_win_c} "${CMAKE_CURRENT_SOURCE_DIR}/lfs.c" PROPERTIES COMPILE_OPTIONS "-D_WIN32")','set_source_files_properties(${_xw_win_c} PROPERTIES COMPILE_OPTIONS "-D_WIN32")\n    set_source_files_properties("${CMAKE_CURRENT_SOURCE_DIR}/lfs.c" PROPERTIES COMPILE_OPTIONS "-include;xw_lfs.h")'))
t=open(R+"src/3rd party/lua-extensions/base.cpp",encoding="utf-8",errors="surrogateescape",newline="").read()
n=re.sub(r'#include "luasocket[/\\]socket\.h"','#ifndef XW_WINDOWS\n#include "luasocket/socket.h"\n#endif',t) if "ifndef XW_WINDOWS" not in t else t
if n!=t: open(R+"src/3rd party/lua-extensions/base.cpp","w",encoding="utf-8",errors="surrogateescape",newline="").write(n); print("patched base.cpp")
# Wine/Windows branch of the validation-layer setup (VK_INSTANCE_LAYERS), as the MinGW build uses
sub("src/Layers/xrRenderPC_R5/R5VulkanCore.cpp",("        layers.push_back(ValidationLayer);\n#if !defined(_WIN32)","        layers.push_back(ValidationLayer);\n#if !defined(_WIN32) && !defined(XW_WINDOWS)"),("    try\n    {\n#if defined(_WIN32)\n        if (!force_validation_layer_environment())","    try\n    {\n#if defined(_WIN32) || defined(XW_WINDOWS)\n        if (!force_validation_layer_environment())"))
sub("cmake/XRayDxc.cmake",("    elseif(UNIX)","""    elseif(XW_WINDOWS)
        set(_dxc_runtime "${_dxc_root}/bin/windows-x64/dxcompiler.dll")
        add_library(xray_dxc SHARED IMPORTED GLOBAL)
        set_target_properties(xray_dxc PROPERTIES IMPORTED_LOCATION "${_dxc_runtime}" IMPORTED_IMPLIB "${XW_IMP}/dxcompiler.lib" INTERFACE_INCLUDE_DIRECTORIES "${_dxc_include_dir}")
    elseif(UNIX)"""),("    if(UNIX)\n        set_property","    if(UNIX AND NOT XW_WINDOWS)\n        set_property"))
f="src/3rd party/luajit-2/src/CMakeLists.txt"; t=open(R+f).read()
if "XW_WINDOWS" not in t: open(R+f,"w").write("""if(XW_WINDOWS) # prebuilt by scripts/build-luajit.sh
    add_library(lua51 STATIC IMPORTED GLOBAL)
    set_target_properties(lua51 PROPERTIES IMPORTED_LOCATION "${XW_LUAJIT}/lua51.lib" INTERFACE_INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}")
    return()
endif()
"""+t)
sub("src/3rd party/crypto/CMakeLists.txt",("if(NOT WIN32)","if(NOT WIN32 AND NOT XW_WINDOWS)"),("if(WIN32)","if(WIN32 OR XW_WINDOWS)"))
sub("src/xrCore/CMakeLists.txt",('PROPERTIES COMPILE_OPTIONS "-msse4.2"','PROPERTIES SKIP_PRECOMPILE_HEADERS ON COMPILE_OPTIONS "-msse4.2"'))
# the overload the build agent's fix leaves: same const cast as get_object_by_name
sub("src/xrGame/script_game_object_script2.cpp",("class_<CScriptGameObject> script_register_game_object1(","static CScriptGameObject* get_object_by_index(CScriptGameObject* instance, int index)\n{\n	return SafeWrapBase::execute(instance, &CScriptGameObject::GetObjectByIndex, index);\n}\n\nclass_<CScriptGameObject> script_register_game_object1("),('SAFE_WRAP((CScriptGameObject *(CScriptGameObject::*)(int))(&CScriptGameObject::GetObjectByIndex))','&get_object_by_index'))
