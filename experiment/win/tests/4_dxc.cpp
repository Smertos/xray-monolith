// xw portable path: DXC's own WinAdapter.h (used on Linux) instead of windows.h
#include <cstdio>
#include <cstring>
#include <string>
#include <atomic>
#undef _WIN32
#include <dxc/WinAdapter.h>
#include <dxc/dxcapi.h>
template <class T> struct P { T* p = nullptr; ~P() { if (p) p->Release(); } T* operator->() { return p; } void** pp() { return (void**)&p; } };
static int includes;
struct Inc final : IDxcIncludeHandler { IDxcUtils* u; // callback implemented by us, called by the MSVC-built DLL
  HRESULT QueryInterface(REFIID, void** o) override { *o = this; return S_OK; } ULONG AddRef() override { return 1; } ULONG Release() override { return 1; }
  HRESULT LoadSource(LPCWSTR, IDxcBlob** o) override { ++includes; static const char t[] = "float4 tint() { return float4(1,0.5,0.25,1); }\n"; IDxcBlobEncoding* b = nullptr; HRESULT h = u->CreateBlob(t, sizeof t - 1, DXC_CP_UTF8, &b); *o = b; return h; } };
int main() {
  P<IDxcUtils> u; P<IDxcCompiler3> c; HRESULT a = DxcCreateInstance(CLSID_DxcUtils, __uuidof(IDxcUtils), u.pp()), b = DxcCreateInstance(CLSID_DxcCompiler, __uuidof(IDxcCompiler3), c.pp()); std::printf("create %08x %08x\n", (unsigned)a, (unsigned)b); if (a || b) return 1;
  static const char src[] = "#include \"tint.hlsli\"\nTexture2D t:register(t0); SamplerState s:register(s0);\nfloat4 main(float2 uv:TEXCOORD0):SV_Target { return t.Sample(s, uv) * tint(); }\n";
  DxcBuffer in{src, sizeof src - 1, DXC_CP_UTF8}; LPCWSTR args[] = {L"x.hlsl", L"-E", L"main", L"-T", L"ps_6_0", L"-spirv", L"-fspv-target-env=vulkan1.3"}; Inc inc; inc.u = u.p;
  P<IDxcResult> r; HRESULT h = c->Compile(&in, args, 7, &inc, __uuidof(IDxcResult), r.pp()); HRESULT st = -1; if (r.p) r->GetStatus(&st); std::printf("compile %08x status %08x include-callbacks=%d\n", (unsigned)h, (unsigned)st, includes);
  P<IDxcBlobUtf8> e; if (r.p) r->GetOutput(DXC_OUT_ERRORS, __uuidof(IDxcBlobUtf8), e.pp(), nullptr); if (e.p && e->GetStringLength()) std::printf("%s\n", e->GetStringPointer()); if (h || st) return 2;
  P<IDxcBlob> o; r->GetOutput(DXC_OUT_OBJECT, __uuidof(IDxcBlob), o.pp(), nullptr); unsigned m[2]; std::memcpy(m, o->GetBufferPointer(), 8); std::printf("SPIR-V %zu bytes magic %08x version %u.%u\n", (size_t)o->GetBufferSize(), m[0], m[1] >> 16, (m[1] >> 8) & 255);
  in.Ptr = "float4 main():SV_Target{return nope;}"; in.Size = 37; P<IDxcResult> r2; c->Compile(&in, args, 7, nullptr, __uuidof(IDxcResult), r2.pp()); r2->GetStatus(&st); P<IDxcBlobUtf8> e2; r2->GetOutput(DXC_OUT_ERRORS, __uuidof(IDxcBlobUtf8), e2.pp(), nullptr); std::printf("bad shader status %08x: %.60s\n", (unsigned)st, e2.p ? e2->GetStringPointer() : "");
  return m[0] == 0x07230203 && includes == 1 && st ? 0 : 3;
}
