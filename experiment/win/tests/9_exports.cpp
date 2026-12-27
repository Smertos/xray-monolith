// argv[1]: lines "dll name". Resolves every one with GetProcAddress on this Windows.
#include <cstdio>
#include <fstream>
#include <map>
#include <string>
extern "C" { void* LoadLibraryA(const char*); void* GetProcAddress(void*, const char*); }
int main(int argc, char** argv) { std::ifstream f(argc > 1 ? argv[1] : "imports.txt"); std::string d, n; std::map<std::string, std::pair<int, int>> c; int miss = 0;
  while (f >> d >> n) { void* h = LoadLibraryA(d.c_str()); void* p = h ? GetProcAddress(h, n.c_str()) : nullptr; auto& k = c[d]; ++k.first; if (!p) { ++k.second; ++miss; std::printf("MISSING %s %s\n", d.c_str(), n.c_str()); } }
  for (auto& [k, v] : c) std::printf("%s: %d checked, %d missing\n", k.c_str(), v.first, v.second); if (c.empty()) return 2; return miss != 0; }
