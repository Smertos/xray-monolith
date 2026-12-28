C="/opt/llvm/bin/clang++ -std=c++26 -O2"; rm -f *.pcm
printf 'export module a;\nexport struct V{float x; V&s(float a){x=a;return *this;}}; extern "C" int puts(const char*); export inline const V v=(puts("init v"),V().s(1.f));' > a.cppm
printf 'module;\nexport module b;\nexport import a;\nexport float g(){return v.x;}' > b.cppm
printf 'import b;\nextern "C" int printf(const char*,...);\n float y=v.x; int main(){printf("%%f %%f\\n",y,g());}' > u.cpp
$C --precompile a.cppm -o a.pcm; $C --precompile -fmodule-file=a=a.pcm b.cppm -o b.pcm; for f in a b; do $C -fmodule-file=a=a.pcm -c $f.pcm -o $f.o; done; $C -fmodule-file=a=a.pcm -fmodule-file=b=b.pcm u.cpp b.o a.o -o u && ./u; nm -C u.o a.o 2>/dev/null| grep -v " U"
