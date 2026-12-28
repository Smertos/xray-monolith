#!/usr/bin/env python3
import sys; sys.path.insert(0,'/root/w')
from mz import *
O=W+'src/modules/'
STD=set('algorithm any array atomic barrier bit bitset charconv chrono codecvt compare complex concepts condition_variable coroutine deque exception execution expected filesystem format forward_list fstream functional future initializer_list iomanip ios iosfwd iostream istream iterator latch limits list locale map memory memory_resource mutex new numbers numeric optional ostream print queue random ranges ratio regex scoped_allocator semaphore set shared_mutex source_location span sstream stack stacktrace stdexcept stop_token streambuf string string_view strstream syncstream system_error thread tuple type_traits typeindex typeinfo unordered_map unordered_set utility valarray variant vector version'.split())
CSTD={'cfenv':'fenv.h','cstdlib':'stdlib.h','cstring':'string.h','cmath':'math.h','cstdio':'stdio.h','ctime':'time.h','cwchar':'wchar.h','cstdint':'stdint.h','cctype':'ctype.h','cassert':'assert.h','clocale':'locale.h','csignal':'signal.h','cwctype':'wctype.h','cstddef':'stddef.h','cstdarg':'stdarg.h','climits':'limits.h','cfloat':'float.h','cerrno':'errno.h','csetjmp':'setjmp.h','cinttypes':'inttypes.h'}
PRE=['stdarg.h','stddef.h','stdint.h','limits.h','float.h','errno.h','assert.h','stdio.h','stdlib.h','string.h','math.h','time.h']
def write(p,s):
    os.makedirs(os.path.dirname(p),exist_ok=True)
    if not os.path.exists(p) or open(p,encoding='latin-1').read()!=s: open(p,'w',encoding='latin-1',newline='').write(s)
# ---------- include directives of a file -> target
base=collections.defaultdict(list)
for h in seen: base[h.split('/')[-1].lower()].append(h)
INC=re.compile(r'^[ \t]*#[ \t]*include[ \t]*(["<])([^">]+)[">]',re.M)
def resolve(f,name):
    n=name.replace('\\','/'); act=set(E.get(f,()))
    if n.startswith('luabind/') and '/3rd party/' not in f: return 'src/3rd party/'+n
    cand=[h for h in base.get(n.split('/')[-1].lower(),[]) if h in act]
    tail='/'.join(x for x in n.split('/') if x not in('..','.')).lower()
    c2=[h for h in cand if h.lower().endswith('/'+tail)] or cand
    if len(c2)>1:
        d=os.path.normpath(os.path.dirname(f)+'/'+n); c2=[h for h in c2 if h.lower()==d.lower()] or c2
    return c2[0] if c2 else None
EXT=re.compile(r'fastdelegate')
ool=collections.defaultdict(list); plain=set()
for x in pickle.load(open('/root/w/ool.pkl','rb')): ool[x[0]].append(x)
VARS={x[3] for v in ool.values() for x in v if x[2]=='VAR_DECL'}
def moved(s,p): return 0  # both words have six letters
def split_defs(f,s):
    # Member definitions outside of a class cannot stand in an export block.
    ds=sorted(ool.get(f,()),key=lambda x:x[5])
    if '\ninline const ' in s and '\nstatic const ' in read(f): # the text moved
        d0=read(f); ds=[d[:5]+(d[5]+moved(d0,d[5]),d[6]+moved(d0,d[6]))+d[7:] for d in ds]
    bad=lambda d:d[4] or (d[8]=='INTERNAL' and re.match(r'\s*(static|IC static|inline static)\b',s[s.rfind('\n',0,d[5])+1:d[6]])) and not fixes.STATIC_OK(f)
    if not any(bad(d) for d in ds): return s
    runs=[]
    for d in ds:
        a=s.rfind('\n',0,d[5])+1
        while a>0:
            p=s.rfind('\n',0,a-1)+1
            if re.match(r'\s*template\s*<[^\n]*>\s*$',s[p:a]) : a=p
            else: break
        b=s.find('\n',d[6]); b=len(s) if b<0 else b+1
        if bad(d):
            if runs and runs[-1][3] and runs[-1][2]==d[1]: runs[-1][1]=max(b,runs[-1][1])
            else: runs.append([a,b,d[1],True])
        else: runs.append([a,b,d[1],False])
    out=s
    for a,b,ns,x in reversed(runs):
        if not x: continue
        n=[q for q in ns.split('/') if q]; n=['::'.join(n)] if len(n)>1 and 'namespace '+'::'.join(n) in s else n; cl_='}'*(len(n)+1); re_=''.join(f' namespace {q} {{' for q in n); nl='\r\n' if '\r\n' in s else '\n'
        out=out[:a]+f'#ifdef XR_MODULE_UNIT{nl}{cl_} extern "C++" {{{re_}{nl}#endif{nl}'+out[a:b]+('' if out[a:b].endswith('\n') else nl)+f'#ifdef XR_MODULE_UNIT{nl}{cl_} export extern "C++" {{{re_}{nl}#endif{nl}'+out[b:]
    return out
for p_ in part:
    if root(p_) in cl: cl.setdefault(p_,cl[root(p_)])
CONSTS=open('/root/w/consts.txt').read().split(); CDONE=set()
CRE=re.compile(r'(?m)^([ \t]*(?:namespace \w+ \{[ \t]*)?)(?!.*\b(?:inline|IC|extern|define|typedef|return|using)\b)((?:static[ \t]+)?(?:[\w:]+[ \t]+)*?(?:const|constexpr|LPCSTR)\b[^\n;(){}=]*?\b('+'|'.join(CONSTS)+r')\b[ \t]*(?:\[[^\]\n]*\])?\s*[=({])')
def inline_consts(f,s):
    # an exported constant that is not inline makes every importer run the module's initializer
    def r(m):
        if '(TTime)' in s[m.end():m.end()+8] or m[3]=='END_EPS' and f.endswith('animation_blend.h'): return m[0] # a local
        CDONE.add(m[3]); return m[1]+'inline '+re.sub(r'^static[ \t]+','',m[2])
    return CRE.sub(r,s)
def rewrite(f,islate=None):
    """wraps the includes that a module replaces; returns text, targets"""
    s=read(f)
    if s.startswith('\xef\xbb\xbf'): s=s[3:]
    if f in MS or f in part: s=re.sub(r'(?m)^static((?: const)? (?:u32 const|const (?:float|LPCSTR|Fvector|dReal|u32|int)) \w+)',r'inline\1',s)
    s=split_defs(f,s)
    if f in MS or f in part: s=inline_consts(f,s)
    lines=s.split('\n'); tg=[]; mark=[]
    for i,l in enumerate(lines):
        m=INC.match(l)
        if not m: mark.append(None); continue
        t=resolve(f,m.group(2)); g=tgroup(t) if t in thirdset else None
        if t in MS and f in cl and cl[t]==cl[f]: tg.append(('text',t)); mark.append(None)
        elif t in MS: tg.append(t); mark.append(1)
        elif t in part and root(t) in MS and (f.endswith('.cpp') or f=='src/xrSound/stdafx.h') and re.search(r'#\s*pragma\s+once',read(t)): tg.append(root(t)); mark.append(1)
        elif g and t: tg.append('third.'+g); mark.append(1)
        else:
            if t in U or t in part: tg.append(('text',t))
            elif t is None or t.startswith('/'): tg.append(('sys',m.group(2)))
            else: tg.append(('text3',t))
            mark.append(None)
    out=[];i=0;cr='\r' if lines and lines[0].endswith('\r') else ''
    while i<len(lines):
        if mark[i]:
            j=i
            while j+1<len(lines) and (mark[j+1] or (not lines[j+1].strip() and j+2<len(lines) and mark[j+2])): j+=1
            out.append('#ifndef XR_MODULES'+cr); out+=lines[i:j+1]; out.append('#endif'+cr); i=j+1
        else: out.append(lines[i]); i+=1
    return '\n'.join(out),tg
thirdset=set(third)
# ---------- macros
LIB=[('opcode',r'xrCDB/(OPC_|Opcode)'),('vulkan',r'/(vulkan-headers|volk)/'),('ode',r'/ode/|ode_redefine|xrPhysics/MathUtilsOde|dTriCollider'),('lua',r'luajit|luabind|lua_ext'),('imgui',r'/imgui')]
def mgroup(f):
    if VENDOR.search(f): return None
    for n,p in LIB:
        if re.search(p,f): return n
    if '/3rd party/' in f or f.startswith('sdk/'): return None
    return 'xr'
def closure_macros():
    g=collections.defaultdict(dict)
    fixes.NOMACRO|=VARS; want=[k for k in users if k not in fixes.NOMACRO]; done=set()
    while want:
        k=want.pop()
        if k in done or k in fixes.NOMACRO: continue
        done.add(k)
        for f,v in defs.get(k,{}).items():
            if f in textual and size.get(f,0): continue
            n=mgroup(f)
            if n is None: continue
            if n=='xr' and k in g[n] : 
                if len(v)<=len(g[n][k]): continue
            g[n][k]=v; want+=re.findall(r'\b[A-Za-z_]\w*',v)
    return g
mg=closure_macros(); mg['xr'].update(fixes.MACROS); mg['opcode']['IR']=defs['IR']['src/xrCDB/OPC_FPU.h']
for m_ in re.finditer(r'^static const (Vk\w+) (VK_\w+) = (\w+);',read('src/3rd party/vulkan-headers/include/vulkan/vulkan_core.h'),re.M): mg['vulkan'][m_[2]]=f' (static_cast<{m_[1]}>({m_[3]}))'
def macro_files():
    for n,m in mg.items():
        s='#pragma once\n// Macros that a module cannot export. Generated from the headers that define them.\n'
        for k,v in m.items(): s+=(f'#undef {k}\n' if k in('FLT_MAX','FLT_MIN','M_PI') else '')+f'#define {k}{v}\n' if not v or v[0] in '( ' else f'#define {k} {v}\n'
        write(O+f'macros/{n}.h',s)
    s='#pragma once\n// What each module unit and each importing source includes: no declaration of ours.\n'
    write(O+'xrPrelude.h','#pragma once\n#ifdef XR_MODULE_UNIT\n'+''.join(f'#include <{h}>\n' for h in PRE)+'#else\n// import std.compat provides the functions. A source includes stdio.h, math.h and\n// so on itself where it needs a macro or a POSIX function of them.\n'+''.join(f'#include <{h}>\n' for h in PRE[:7]+['alloca.h','strings.h'])+'#endif\n'); s+='#include "xrPrelude.h"\n// xrCore replaces these macros of the C headers.\n'+''.join(f'#undef {k}\n' for k in 'M_PI M_SQRT1_2 PI abs min max _MIN _MAX'.split())+'#define XR_CORE_MACROS\n#include "macros/xr.h"\n'
    write(O+'xrModules.h',s)
    for h in STD: write(O+'shim/'+h,'// import std.compat provides this.\n')
    for h,c in CSTD.items(): write(O+'shim/'+h,f'#include <{c}>\n')
    for h in ('stdlib.h','math.h'): write(O+'shim/'+h,f'#pragma once\n#define _GLIBCXX_INCLUDE_NEXT_C_HEADERS\n#include_next <{h}>\n#undef _GLIBCXX_INCLUDE_NEXT_C_HEADERS\n'+('#undef isfinite\n#undef isnan\n#undef isinf\n#undef isnormal\n#undef signbit\n#undef fpclassify\n#undef isgreater\n#undef isless\n#undef isunordered\n#ifdef XR_CORE_MACROS\n// xrCore has its own constants, as float.\n#undef M_PI\n#undef M_SQRT1_2\n#endif\n' if h[0]=='m' else ''))
def mod(c): return 'xr.'+c if not c.startswith('third.') else 'xr.'+c
def groups_in(hs):
    return sorted({mgroup(x) for x in hs}&(set(mg)-{'xr'}))
seen_files=collections.defaultdict(set)
clos_text={}
def clo(h):
    if h not in clos_text:
        s=set();st=[h]
        while st:
            x=st.pop()
            if x in s: continue
            s.add(x); st+=[y for y in E.get(x,()) if y.startswith(('src/','sdk/'))]
        clos_text[h]=s
    return clos_text[h]
def mgroups_for(hs): return groups_in({x for h in hs for x in clo(h)})
def sysinc(h):
    out=set()
    for x in {h}|{p for p in part if root(p)==h}|(clo(h)&(textual)):
        for m in INC.finditer(read(x)):
            t=resolve(x,m.group(2))
            if m.group(2) in ('ctype.h','wctype.h','signal.h','locale.h','wchar.h','setjmp.h') or (t is None and any(True for a in E.get(x,()) if a.startswith('/') and a.endswith('/'+m.group(2)))) or (t and t.startswith('/')):
                if m.group(2) not in STD and m.group(2) not in CSTD and m.group(2) not in PRE: out.add(m.group(2))
    return out-fixes.NOSYS
def blocks(hs):
    s='';cur=None
    for h in hs:
        k='extern "C++"' if h in plain else 'export extern "C++"'
        if k!=cur: s+=('}\n' if cur else '')+k+'\n{\n'; cur=k
        s+=f'#include "{h[4:] if h.startswith("src/") else "../"+h}"\n'
    return s+'}\n'
PCH={re.search(r'CMakeFiles/([^/]+)\.dir',k).group(1):{h for h in v if not h.endswith('/Actor.h')} for k,v in E.items() if k.endswith('cmake_pch.hxx')}
SYS=collections.defaultdict(set)
if os.path.exists('/root/w/sys.json'):
    for k,v in json.load(open('/root/w/sys.json')).items(): SYS[k]=set(v)
_x={}
SYSOK=set('nmmintrin.h smmintrin.h tmmintrin.h pmmintrin.h malloc.h ctype.h wctype.h wchar.h locale.h signal.h inttypes.h unistd.h fcntl.h dirent.h glob.h pthread.h sched.h strings.h utime.h poll.h sys/stat.h sys/types.h sys/mman.h sys/time.h sys/wait.h sys/utsname.h sys/socket.h sys/sysinfo.h sys/statvfs.h spawn.h dlfcn.h execinfo.h ucontext.h cpuid.h immintrin.h xmmintrin.h emmintrin.h pmmintrin.h smmintrin.h SDL3/SDL.h'.split())
def extinc(h):
    if h not in _x:
        _x[h]=set()
        for m in INC.finditer(read(h)):
            t=resolve(h,m.group(2)) if h in E else None
            if t and (t.startswith(('/opt/','/usr/lib')) or (t in thirdset and not tgroup(t) and t not in fixes.OWNED)) and not re.search(r'/include/c\+\+/',t) and m.group(2) not in PRE and m.group(1)=='<': _x[h].add(m.group(2))
    return _x[h]
DIRECT={}
def third_edit(h):
    # a module can't export a name that is local to one file
    if h.endswith('/vulkan/vulkan_core.h'):
        s=re.sub(r'(?m)^static const (Vk\w+ VK_)',r'XR_VK_CONST \1',read(h)); i=s.index('#include "vk_platform.h"')
        return s[:i]+'#ifdef XR_MODULE_UNIT\n#define XR_VK_CONST inline const\n#else\n#define XR_VK_CONST static const\n#endif\n'+s[i:]
    if h.endswith(('/imgui.h','/imgui_internal.h')): return re.sub(r'(?m)^([ \t]*)(?:IM_MSVC_RUNTIME_CHECKS_OFF )?(?:template<[^>\n]*> *)?(static inline|static) (?=[^;{(]*\()',lambda m:m[0].replace(m[2],'inline') if not m[1] or m[2]=='static inline' else m[0],read(h))
    if h.endswith('/ode/include/ode/config.h'): return read(h).replace('typedef unsigned int    uint;','#ifndef XR_MODULE_UNIT // glibc has it, and GCC 16 crashes on the second one\ntypedef unsigned int    uint;\n#endif')
def main():
    write(O+'std-only.txt','') if 0 else None
    macro_files()
    files=[]
    for h in third:
        e=third_edit(h)
        if e: write(W+h,e); continue
        if tgroup(h)=='lua' and h.startswith('src/'): write(W+h,fixes.edit(h,split_defs(h,read(h))))
    hdrs=set(M)|{p for p in part}|{h for h in textual if not VENDOR.search(h)}
    tg={}
    for h in hdrs|set(textual)|{h for h in third if not tgroup(h) and set(E.get(h,()))&(MS|set(textual))}:
        s,t=rewrite(h); tg[h]=t; write(W+h,fixes.edit(h,s))
    late_left=set()
    def alltargets(f):
        out=set();vis=set();st=[f]
        while st:
            x=st.pop()
            if x in vis: continue
            vis.add(x)
            for t in tg.get(x,()):
                if isinstance(t,tuple):
                    if t[0] in('text','text3'): st.append(t[1])
                elif t in late and x in T.get(t,()) and x in cl: late_left.add((x,t))
                else: out.add(t)
        return out
    # module units
    stat0=[]
    for c in C:
        hs=emit(c); own=set(hs); exp=set();imp=set();sysh=set()
        for h in hs:
            sysh|=sysinc(h)
            at={t for t in alltargets(h) if not (t in late and h in T.get(t,()))}
            for t in at|{x for t in at for x in inl.get(t,()) if x!=h and h not in T.get(x,())}:
                if t.startswith('third.'): exp.add(t)
                elif cl[t]!=c: exp.add(cl[t])
            for t in SD[h]|TD[h]:
                if cl[t]!=c: imp.add(cl[t])
        for a in fixes.IMPORT.get(c,[]): imp.add(a)
        exp|=set(fixes.EXPORT.get(c,[]))
        for h in hs: # headers that name a library's types without including it
            if re.search(r'\bluabind\b',TXT[h]): imp.add('third.lua')
            if re.search(r'\bd(?:Real|GeomID|SpaceID|BodyID|JointID|WorldID)\b',TXT[h]): imp.add('third.ode')
        pure=C[c]['key'].endswith('.pure')
        if c!='core' and not pure: imp.add('core')
        if os.environ.get('XR_EXPORT'): exp|=imp-{'core','third.lua'}
        imp-=exp; bad=[x for x in exp|imp if x in C and x!=c and reaches(x,c)]
        assert not bad,(c,bad)
        s='module;\n#include "xr'+('Prelude' if pure else 'Modules')+'.h"\n'+''.join(f'#include "macros/{g}.h"\n' for g in mgroups_for(hs))+''.join(f'#include <{x}>\n' for x in sorted(sysh))+''.join(f'#include {x}\n' for h in hs for x in fixes.GMF.get(h,[]))
        have=(set() if pure else set(mg['xr']))|{k for g in mgroups_for(hs) for k in mg[g]}; loc={}; incl=set(hs)|{x for h in hs for x in clo(h) if x in textual}
        for h in hs:
            for k in set(re.findall(r'\b[A-Za-z_]\w*',TXT[h])):
                if k in defs and k not in have and k not in VARS and not set(defs[k])&incl and k not in fixes.NOLOCAL:
                    ds=[x for x in defs[k] if (not x in thirdset or tgroup(x)) and all(x in srcs[t] for t in seen[h])]
                    if ds: loc[k]=defs[k][ds[0]]
        s+=''.join(f'#define {k}{v}\n' if not v or v[0] in '( ' else f'#define {k} {v}\n' for k,v in sorted(loc.items()))
        if loc: stat0.append((c,sorted(loc)))
        s+=f'export module {mod(c)};\n'+('export import std.compat;\n' if c=='core' else 'import std.compat;\n')
        s+=''.join(f'export import {mod(x)};\n' for x in sorted(exp))+''.join(f'import {mod(x)};\n' for x in sorted(imp))
        s+=blocks(hs)
        write(O+f'{mod(c)}.cppm',s); files.append(f'{mod(c)}.cppm')
    for g,hs in entries.items():
        hs=fixes.THIRD.get(g,hs)
        s='module;\n#include "xrModules.h"\n'+fixes.THIRDPRE.get(g,'')
        s+=f'export module xr.third.{g};\nimport std.compat;\n'+blocks(hs)
        write(O+f'xr.third.{g}.cppm',s); files.append(f'xr.third.{g}.cppm')
    low=['xr.core.cppm','xr.third.fastdelegate.cppm']
    write(O+'modules.cmake','set(XR_CORE_MODULE_UNITS\n'+''.join('    '+f+'\n' for f in low)+')\nset(XR_MODULE_UNITS\n'+''.join('    '+f+'\n' for f in sorted(files) if f not in low)+')\n')
    for f in os.listdir(O):
        if f.endswith('.cppm') and f not in files: os.remove(O+f)
    # GCC 16 forgets the virtual table of a class that one module declares and another defines
    import fwd
    fw=set();de=collections.defaultdict(set)
    for c in C:
        for g_ in C[c]['items']:
            for h in g_:
                for f in [h]+[p for p in part if root(p)==h]+[x for x in clo(h) if x in textual]:
                    o,d=fwd.decls(TXT.get(f) or read(f)); fw|={(n,k) for n,_,k in o}
                    for n,t,k in d: de[k].add((n,t))
    REDECL={k:next(iter(sorted(v))) for k,v in de.items() if any((n,k) in fw for n,_ in v) and len(v)==1}
    # sources
    stat=collections.Counter()
    inccpp=set();st=list(srcfiles)
    while st:
        x=st.pop()
        for y in E.get(x,()):
            if y.startswith('src/') and y.endswith('.cpp') and y not in inccpp and '/3rd party/' not in y: inccpp.add(y); st.append(y)
    for y in inccpp:
        s_,t_=rewrite(y); tg[y]=t_
        if y not in srcfiles: write(W+y,fixes.edit(y,s_))
    print('included sources',sorted(x.split('/')[-1] for x in inccpp))
    for f in srcfiles:
        if f in fixes.SRC_TEXTUAL: stat['left textual']+=1; continue
        s,t=rewrite(f); tl=t; tg[f]=t; ts=alltargets(f)
        for t0,f0 in srcs:
            if f0==f:
                SYS[f]|=set(fixes.TARGET_SYS.get(t0,()))
                for h in PCH.get(t0,()):
                    if h in MS: ts.add(h)
                    elif h in U: tg.setdefault(('pch',h),[('text',h)]); ts|=alltargets(('pch',h))
        for t in ts:
            if t in MS: SYS[f]|=extinc(t)
        for m in INC.finditer(read(f)):
            n=m.group(2); n=CSTD.get(n,n)
            t=resolve(f,m.group(2))
            if m.group(1)=='<' and n not in STD and n.endswith('.h') and n not in PRE and (t is None or t.startswith('/')) and n in SYSOK: SYS[f].add(n)
        if any(isinstance(y,tuple) and y[1] and 'cximage' in str(y[1]) for y in tl): SYS[f].add('ctype.h')
        nocore=any(k in NOCORE for k in srcs if k[1]==f)
        ts|={x for t in ts for x in inl.get(t,())}|{h for k,h in fixes.SRC_HDR.items() if f.endswith(k)}
        DIRECT[f]={t for t in ts if t in cl}
        if not ts: stat['no import']+=1; write(W+f,s); continue
        if f.startswith('src/xrCore/'): ts={t for t in ts if cl.get(t,t) in('core','third.fastdelegate')}
        im=sorted({cl[t] if t in cl else t for t in ts}|set(fixes.SRC_IMPORT.get(f,[]))|(set() if nocore else {'core'}))
        nl='\r\n' if '\r\n' in s[:2000] else '\n'
        gs=mgroups_for([t for t in E.get(f,()) if t.startswith(('src/','sdk/'))])
        loc={}
        if f.startswith('src/xrCDB/OPC_') and 'opcode' not in gs: gs=gs+['opcode']
        have=(set() if nocore else set(mg['xr']))|{k for g in gs for k in mg[g]}
        sees=set().union(*[srcs[k] for k in srcs if k[1]==f])
        textual_here=set();st=[t[1] for t in tl if isinstance(t,tuple) and t[0] in('text','text3')]
        while st:
            x=st.pop()
            if x in textual_here: continue
            textual_here.add(x); st+=[y[1] for y in tg.get(x,()) if isinstance(y,tuple) and y[0] in('text','text3')]
        for x in textual_here: # C headers come before the imports, wherever the text that needs them is
            for m in INC.finditer(read(x)) if x.startswith(('src/','sdk/')) else ():
                n=CSTD.get(m.group(2),m.group(2))
                if m.group(1)=='<' and (n in PRE[7:] or n=='fenv.h' or n in SYSOK and resolve(x,m.group(2)) in(None,) or n in SYSOK and str(resolve(x,m.group(2))).startswith('/usr')): SYS[f].add(n)
        tk=set(re.findall(r'\b[A-Za-z_]\w*',read(f)))
        for x in textual_here:
            if x in U or x in part or x in inccpp: tk|=set(re.findall(r'\b[A-Za-z_]\w*',TXT.get(x) or read(x)))
        for k in sorted(tk):
            if k in defs and k not in have and k not in VARS and not re.search(r'#\s*define\s+'+k+r'\b',read(f)):
                ds=[x for x in defs[k] if x in sees and x not in textual_here and not x.startswith('sdk/') and not (x in thirdset and not tgroup(x))]
                if ds: loc[k]=defs[k][ds[0]]
        lm=''.join(f'#define {k}{v}\n' if not v or v[0] in '( ' else f'#define {k} {v}\n' for k,v in loc.items()); stat['local macros']+=len(loc)
        if f.startswith('src/') and not fixes.OWN_C_OK: pass
        for m in INC.finditer(read(f)):
            n=CSTD.get(m.group(2),m.group(2))
            if m.group(1)=='<' and n in PRE[7:]+['fenv.h']: SYS[f].add(n)
        b='#ifdef XR_MODULES\n'+''.join(f'#include <{x}>\n' for x in sorted(SYS.get(f,())))+'#include "xr'+('Prelude' if nocore else 'Modules')+'.h"\n'+''.join(f'#include "macros/{g}.h"\n' for g in gs)+lm+'import std.compat;\n'+''.join(f'import {mod(x)};\n' for x in im)+'#endif\n'
        own_=sorted({m[1] for m in re.finditer(r'\b(\w+)\s*::\s*~?\w+\s*\(',read(f)) if m[1] in REDECL})
        if 0: b+='#if defined(XR_MODULES) && defined(__GNUC__) && !defined(__clang__)\n// GCC 16 emits the virtual table of a class only if this file names it again.\n'+''.join((f'namespace {REDECL[k][0]} {{ ' if REDECL[k][0] else '')+f'{REDECL[k][1]} {k};'+(' }' if REDECL[k][0] else '')+'\n' for k in own_)+'#endif\n'
        # after the leading comment block
        if s.startswith('\xef\xbb\xbf'): s=s[3:]
        m=re.match(r'(?:\s*(?://[^\n]*\n|/\*.*?\*/[ \t\r]*\n))*',s,re.S); k=m.end()
        write(W+f,fixes.edit(f,s[:k]+b.replace('\n',nl)+s[k:])); stat['imports']+=1
    print(stat0); print(dict(stat),'units',len(files),'macros',{k:len(v) for k,v in mg.items()})
main()

print('constants not made inline:',sorted(set(CONSTS)-CDONE))

if not os.path.exists('/root/w/direct.pkl'): pickle.dump(DIRECT,open('/root/w/direct.pkl','wb')) # fixed, so that the plan does not drift
