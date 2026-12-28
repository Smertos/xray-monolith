# forward declarations of module headers, by namespace: class names a unit declares but does not define
import re,collections,sys
def decls(s):
    s=re.sub(r'/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'',' ',s,flags=re.S); s=re.sub(r'(?m)^[ \t]*#(?:[^\n]*\\\n)*[^\n]*$','',s)
    st=[];out=[];df=[];pend=''
    for m in re.finditer(r'([{};])|([^{};]+)',s):
        if m[2]: pend=m[2].strip(); continue
        c=m[1]; ns=all(x is not None for x in st)
        if c=='{':
            n=re.search(r'namespace\s+([\w:]*)$',pend); e=re.search(r'extern\s*$',pend)
            k=re.match(r'^(?:.*\s)?(class|struct)\s+(?:\w+\s+)*?(\w+)\s*(?:final\s*)?(?::[^:].*)?$',pend,re.S)
            if ns and k and 'template' not in pend and '=' not in pend.split(':')[0]: df.append(('::'.join(x for x in st if x),k[1],k[2]))
            st.append(n[1] if n else '' if e else None)
        elif c=='}':
            if st: st.pop()
        elif ns:
            k=re.match(r'^(class|struct)\s+(?:(?:XRCORE_API|ENGINE_API|[A-Z_]+_API)\s+)?(\w+)$',pend)
            if k: out.append(('::'.join(x for x in st if x),k[1],k[2]))
        pend=''
    return out,df
