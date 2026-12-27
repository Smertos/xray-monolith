// xrCore on the portable path: memory, strings, log, virtual FS over a real directory, INI, compression, crash filter
#include "stdafx.h"
#include <filesystem>
#include <fstream>
#include <thread>
#include "xr_ini.h"
#include "FS.h"
#include "LocatorAPI.h"
#include "lzhuf.h"
// normally provided by xrEngine
u32 build_id = 1; LPCSTR build_date = "prototype"; LPCSTR get_modded_exes_name() { return "xw"; } xr_string get_modded_exes_version_string() { return "0"; }
#include "log.h"
enum Console_mark : int;
bool is_console_mark(Console_mark) { return false; }
static int bad; 
#define T(e) do { bool ok_ = !!(e); std::printf("%s  %s\n", ok_ ? "ok  " : "FAIL", #e); std::fflush(stdout); bad += !ok_; } while (0)
[[gnu::noinline]] static int overflow(int n) { volatile char p[4096]; p[n & 4095] = char(n); return overflow(n + 1) + p[(n * 7) & 4095]; }
int main(int argc, char** argv) {
  namespace f = std::filesystem; f::create_directories("xwfs/gamedata/configs/sub"); f::create_directories("xwfs/appdata/logs"); f::current_path("xwfs");
  std::ofstream("fsgame.ltx") << "$app_data_root$ = true| false| $fs_root$| appdata\\\n$game_data$ = true| true| $fs_root$| gamedata\\\n$game_config$ = true| false| $game_data$| configs\\\n$logs$ = true| false| $app_data_root$| logs\\\n";
  std::ofstream("gamedata/configs/a.ltx", std::ios::binary) << "[base]\r\nx = 5\r\nname = \"wolf\"\r\n[child]:base\r\npos = 1.5, 2.25, -3\r\n#include \"sub\\b.ltx\"\r\n"; std::ofstream("gamedata/configs/sub/b.ltx", std::ios::binary) << "[inc]\r\nflag = on\r\n";
  Core._initialize("xw", nullptr, TRUE, "fsgame.ltx"); std::printf("user=%s path=%s\n", Core.UserName, Core.ApplicationPath);
  void* p = xr_malloc(1000); p = xr_realloc(p, 5000); T(p); xr_free(p); shared_str a("same"), b("same"); T(a._get() == b._get());
  string_path n; T(FS.exist(n, "$game_config$", "a.ltx")); T(FS.exist(n, "$game_config$", "sub\\b.ltx")); T(!FS.exist(n, "$game_config$", "none.ltx"));
  FS.update_path(n, "$game_config$", "a.ltx"); { CInifile ini(n, TRUE); T(ini.section_exist("inc")); T(ini.r_u32("child", "x") == 5); Fvector v = ini.r_fvector3("child", "pos"); T(v.y == 2.25f && v.z == -3.f); T(!xr_strcmp(ini.r_string_wb("base", "name").c_str(), "wolf")); T(ini.r_bool("inc", "flag")); }
  FS_FileSet set; FS.file_list(set, "$game_config$", FS_ListFiles, "*.ltx"); T(set.size() == 2);
  xr_vector<u8> src(100000); for (size_t i = 0; i < src.size(); ++i) src[i] = u8(i * i >> 9); u8 *c = nullptr, *d = nullptr; unsigned cs = 0, ds = 0; _compressLZ(&c, &cs, src.data(), (unsigned)src.size()); _decompressLZ(&d, &ds, c, cs); T(ds == src.size() && !memcmp(d, src.data(), ds)); std::printf("lzhuf %u -> %u\n", ds, cs);
  IWriter* w = FS.w_open("$logs$", "out.bin"); w->w_u32(0xdeadbeef); FS.w_close(w); IReader* r = FS.r_open("$logs$", "out.bin"); T(r && r->r_u32() == 0xdeadbeef); if (r) FS.r_close(r);
  std::vector<std::thread> ts; for (int i = 0; i < 4; ++i) ts.emplace_back([] { for (int k = 0; k < 5000; ++k) { void* q = xr_malloc(16 + k % 500); shared_str s(std::to_string(k).c_str()); xr_free(q); } }); for (auto& t : ts) t.join(); T(true);
  std::printf("failures=%d\n", bad); std::fflush(stdout); if (argc > 1 && argv[1][0] == 's') { Debug._initialize(FALSE); overflow(1); }
  if (argc > 1 && argv[1][0] == 't') { Debug._initialize(FALSE); std::thread([] { throw std::runtime_error("uncaught in thread"); }).join(); }
  if (argc > 1 && argv[1][0] == 'c') { Debug._initialize(FALSE); *(volatile int*)8 = 1; } Core._destroy(); return bad; }
