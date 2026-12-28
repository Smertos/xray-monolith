TEXTUAL={'src/Layers/xrRender/light.h','src/xrCDB/OPC_TreeBuilders.h','src/xrCDB/OPC_BoxBoxOverlap.h','src/xrCDB/OPC_TriBoxOverlap.h','src/xrCDB/OPC_TriTriOverlap.h','src/xrCDB/OPC_RayTriOverlap.h','src/xrCDB/OPC_RayAABBOverlap.h'}
_g='src/xrGame/'
DEPS=[(_g+x,_g+'path_manager.h') for x in ('path_manager_game.h','path_manager_level.h','path_manager_level_straight_line.h','path_manager_game_vertex.h','path_manager_level_flooder.h')]
ORDER={'opcode':['src/xrCDB/Opcode.h']}
NOT_PLAIN=set()
NOMACRO=set('MAP_ROTATION_LIST DIST_TO_PATH_END BEGIN mtAiVision _RELEASE TEMPLATE_SPECIALIZATION PI IR Log null Point override RENDER GAME_RELATIONS_SECT MIN_DIST_TO_ENEMY bDebug DOT CONTACT PTR cover _WIN32_WINNT WIN32_LEAN_AND_MEAN NDEBUG DLL_API pd deg _T interface drand48'.split())
DEPS+=[('src/xrGame/actor_anim_defs.h','src/xrGame/actor_defs.h'),('src/xrGame/physics_shell_scripted.h','src/xrGame/script_game_object.h')]
DEPS.append(('src/xrGame/ui/UITalkWnd.h','src/xrGame/GameObject.h')) # GCC 16 rejects a forward declaration that repeats one it can reach but not see
MACROS={'DLL_API':'','fast_dynamic_cast':'dynamic_cast','interface':'struct','xr_stdcall':'__stdcall'}
IMPORT={};EXPORT={};THIRD={};THIRDPRE={'lua':''}
_L='src/3rd party/'
THIRD['lua']=[_L+'luajit-2/src/lua.hpp']+[_L+'luabind/'+x+'.hpp' for x in 'luabind object functor operator adopt_policy return_reference_to_policy out_value_policy iterator_policy error wrapper_base iterator_pair_policy'.split()]
THIRD['ode']=[_L+'ode/include/ode/'+x for x in ('ode.h','odemath.h','rotation.h','matrix.h')]+[_L+'ode/ode/src/'+x for x in ('objects.h','joint.h','collision_kernel.h','collision_std.h','util.h')]
SRC_TEXTUAL=set();SRC_IMPORT={}
import re
def edit(f,s):
    if f.endswith('xrCore_platform_posix.h'):
        s=s.replace('inline std::unordered_map<void*, std::size_t> mapped_views;','// Built on first use, so that it does not depend on the order of the initializers.\ninline std::unordered_map<void*, std::size_t>& mapped_views()\n{\n    static std::unordered_map<void*, std::size_t> views;\n    return views;\n}').replace('xray_posix_detail::mapped_views.','xray_posix_detail::mapped_views().')
    if f=='src/xrGame/memory_space_impl.h':
        # memory_space.h uses these members in inline functions of its own module, where their definitions are not visible.
        s=s.rstrip()+'\n\n#ifdef XR_MODULE_UNIT\n} extern "C++" {\ntemplate struct MemorySpace::CMemoryObject<CGameObject>;\n} export extern "C++" {\n#endif\n'
    if f.endswith('/R5VulkanMemory.cpp'):
        # The library's implementation needs its macros, so its headers come first, as text.
        a=s.index('#ifdef XR_MODULES'); b=s.index('#endif',a)+7; blk=s[a:b].replace('#include "macros/vulkan.h"\n','').replace('import xr.third.vulkan;\n','')
        s=s[:a]+s[b:]
        s=re.sub(r'#ifndef XR_MODULES\n(#include <volk.h>\n)#endif\n',r'\1',s)
        i=s.index('#include <vk_mem_alloc.h>'); i=s.index('\n',i)+1
        while s[i:].lstrip().startswith(('#pragma','#endif')): i=s.index('\n',s.index('#',i))+1
        s='#ifdef XR_MODULES\n#include <stddef.h>\n#include <stdlib.h>\n#include <stdio.h>\n#include <string.h>\n#include <math.h>\n#include <assert.h>\n#include <inttypes.h>\nimport std.compat;\n#endif\n'+s[:i]+blk+s[i:]
    if f.startswith(('src/xrPhysics/','src/xrGame/')) and ('__aabb_tri.h"' in s or 'dcTriangle.h"' in s or 'dTriColliderMath.h"' in s) and not f.endswith('CalculateTriangle.h'): # CalculateTriangle.h brings both with its module
        s=re.sub(r'(?m)^(#include "(?:(?:../xrPhysics/)?tri-colliderknoopc/)?(?:__aabb_tri|dcTriangle|dTriColliderMath).h")[ \t]*(\r?)$',r'#if !defined(XR_MODULES) || defined(XR_MODULE_UNIT)\2\n\1\2\n#endif\2',s)
    if f in('src/xrGame/screenshots_common.h','src/xrGame/stats_submitter.h','src/xrGame/xr_dsa_verifyer.h'): # one module brings it
        s=re.sub(r'(?m)^(#include "../3rd party/crypto/crypto.h")(\r?)$',r'#ifndef XR_MODULES\2\n\1\2\n#endif\2',s)
    if f=='src/xrGame/actor_anim_defs.h': s=s.replace('[DAMAGE_FX_COUNT]','[ACTOR_DEFS::DAMAGE_FX_COUNT]')
    if f=='src/xrSound/stdafx.h': s=re.sub(r'(?m)^(#include "../xrCore/xr_resource.h")(\r?)$',r'#ifndef XR_MODULES\2\n\1\2\n#endif\2',s)
    if f.startswith('src/xrGame/') and f.endswith('.cpp') and '3rd party/crypto/' in s: s=re.sub(r'(?m)^(#include "../3rd party/crypto/\w+.h")(\r?)$',r'#ifndef XR_MODULES\2\n\1\2\n#endif\2',s)
    if f=='src/xrGame/level_graph_inline.h': s=re.sub(r'(CLevelGraph::CVertex::operator\S+\()const CLevelGraph::CVertex&',r'\1const CVertex&',s)
    if f.endswith('/R5RenderInterface.cpp'):
        s=re.sub(r'(?<![:\w])Matrix4x4\b','xray::render::r5::Matrix4x4',s)
    if f=='src/xrCore/_vector3d.h': s=s.replace('ICF double rsqrt(double v) { return 1.0 / _sqrt(v); }','ICF double xr_rsqrt(double v) { return 1.0 / _sqrt(v); }').replace('l = rsqrt(','l = xr_rsqrt(')
    if '/luabind/' in f:
        nl='\r\n' if '\r\n' in s else '\n'
        s=re.sub(r'(?m)^([ \t]*(?:namespace luabind \{[ \t]*)?)namespace[ \t]*\r?\n([ \t]*)\{',lambda m:f'#ifdef XR_MODULE_UNIT{nl}{m[1]}inline namespace unnamed {{{nl}#else{nl}{m[0]}{nl}#endif',s)
        s=re.sub(r'(?m)^([ \t]*)namespace[ \t]*\{',lambda m:f'#ifdef XR_MODULE_UNIT{nl}{m[1]}inline namespace unnamed {{{nl}#else{nl}{m[0]}{nl}#endif',s)
        s=s.replace('static char msvc_fix[64];','XR_STATIC char msvc_fix[64];').replace('static void* __cdecl luabind_allocator','inline void* __cdecl luabind_allocator')
        s=s.replace('            static int match(R(*)(Args...)','            inline int match(R(*)(Args...)')
        s=s.replace('XR_STATIC char msvc_fix','inline char msvc_fix')
        s=re.sub(r'(?m)^([ \t]+)(detail::policy_cons<[^;\n]*> (?:pure_virtual|return_stl_pair_iterator|return_stl_iterator|yield);|constexpr size_t (?:return_value|result) =|(?:self_type|const_self_type|const const_self_type|[\w:]*self\w*) (?:self|const_self);)',r'\1inline \2',s)
    return s

def STATIC_OK(f): return '/luabind/' in f
THIRDPRE['imgui']='#include <immintrin.h>\n'
THIRDPRE['ode']='#include <immintrin.h>\n'
NOSYS={'sys/utime.h'}

GMF={'src/xrSound/SoundRender_Target.h':['<vorbis/vorbisfile.h>']}
NOLOCAL=set()
CMDLINE={'LUABIND_NO_EXCEPTIONS'}
TARGET_SYS={'xrShaderCompiler':['locale.h','wchar.h'],'xrRenderPC_R5ShaderRuntime':['locale.h'],'xrXMLParser':['ctype.h'],'xrSound':['AL/al.h','AL/alc.h','AL/efx.h','vorbis/codec.h','vorbis/vorbisfile.h']}

OWNED=set()
OWN_C_OK=False

GMF['src/xrSound/stdafx.h']=['<vorbis/codec.h>','<vorbis/vorbisfile.h>']
DEPS+=[('src/xrGame/'+_h,'src/xrGame/configs_common.h') for _h in ('screenshots_common.h','stats_submitter.h','xr_dsa_verifyer.h')]

SRC_HDR={k:'src/xrPhysics/CalculateTriangle.h' for k in ('/dTriCylinder.cpp','/dTriSphere.cpp','/Grenade.cpp','/CustomRocket.cpp')}
SRC_HDR['/game_cl_mp.cpp']='src/xrGame/configs_common.h'
