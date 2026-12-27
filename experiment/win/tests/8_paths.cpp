// Non-ASCII names and paths over 260 characters, through std::filesystem (wide) and the narrow C/POSIX shim the engine uses.
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
extern "C" unsigned GetACP(void);
namespace fs = std::filesystem;
static int bad;
#define T(e) do { bool ok_ = false; try { ok_ = !!(e); } catch (std::exception const& x_) { std::printf("      threw: %s\n", x_.what()); } std::printf("%s  %s\n", ok_ ? "ok  " : "FAIL", #e); bad += !ok_; } while (0)
static bool narrow(std::string const& name) { // create, stat, read back, find in the directory listing
  int d = open(name.c_str(), O_CREAT | O_TRUNC | O_WRONLY, 0600); if (d < 0) return false; bool ok = write(d, "abc", 3) == 3; close(d);
  struct stat s; ok = ok && !stat(name.c_str(), &s) && s.st_size == 3; FILE* f = fopen(name.c_str(), "rb"); char b[4] = {}; ok = ok && f && fread(b, 1, 3, f) == 3 && !strcmp(b, "abc"); if (f) fclose(f);
  auto cut = name.find_last_of('/'); std::string dir = cut == std::string::npos ? "." : name.substr(0, cut), leaf = cut == std::string::npos ? name : name.substr(cut + 1); bool seen = false; if (DIR* q = opendir(dir.c_str())) { while (dirent* e = readdir(q)) seen |= leaf == e->d_name; closedir(q); } unlink(name.c_str()); return ok && seen; }
static bool wide(fs::path const& p) { fs::create_directories(p.parent_path()); { std::ofstream o(p, std::ios::binary); o << "abc"; if (!o) return false; } bool ok = fs::file_size(p) == 3; std::ifstream i(p, std::ios::binary); std::string s; i >> s; return ok && s == "abc"; }
int main(int argc, char** argv) {
  bool utf8 = GetACP() == 65001; char cwd[2048]; std::printf("ACP=%u argv0=%s cwd=%s\n", GetACP(), argv[0], getcwd(cwd, sizeof cwd) ? cwd : "(null)");
  fs::path root = fs::current_path() / "xwpaths"; fs::remove_all(root);
  T(wide(root / u8"\u0416\u0443\u043a \u00e9 \u65e5\u672c.txt")); 
  fs::create_directories(root / "n"); std::string n = "xwpaths/n/"; T(narrow(n + "ascii.txt"));
  if (utf8) { T(narrow(n + "\xC3\xA9.txt")); T(narrow(n + "\xD0\x96\xD1\x83\xD0\xBA.ltx")); T(narrow(n + "\xE6\x97\xA5.ltx")); }
  else std::printf("info  UTF-8 names through the narrow API, no UTF-8 manifest: cyrillic round trip=%d\n", narrow(n + "\xD0\x96\xD1\x83\xD0\xBA.ltx"));
  fs::path deep = root; for (int i = 0; i < 8; ++i) deep /= std::string(40, char('a' + i));
  std::printf("long path length %zu\n", (deep / "f.txt").native().size()); bool lw = false, ln = false; try { lw = wide(deep / "f.txt"); } catch (std::exception const& e) { std::printf("      %s\n", e.what()); }
  std::string rel = "xwpaths"; for (int i = 0; i < 8; ++i) rel += "/" + std::string(40, char('a' + i)); ln = lw && narrow(rel + "/g.txt");
  std::printf("long  std::filesystem=%d narrow shim=%d\n", lw, ln); if (argc > 1) { T(lw); T(ln); } std::error_code ec; fs::remove_all(root, ec); std::printf("failures=%d\n", bad); return bad; }
