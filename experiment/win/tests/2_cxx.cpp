#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iostream>
#include <locale>
#include <memory>
#include <mutex>
#include <random>
#include <regex>
#include <shared_mutex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <typeinfo>
#include <unordered_map>
#include <vector>
namespace fs = std::filesystem;
static int fails; 
#define CHECK(e) do { bool ok = (e); std::printf("%s  %s\n", ok ? "ok  " : "FAIL", #e); fails += !ok; } while (0)
static std::string order; struct S { char c; S(char c) : c(c) { order += c; } }; static S sa('a'), sb('b');
std::atomic<int> dtors{0}; struct T { int v = 5; ~T() { ++dtors; } }; thread_local T tl;
struct Base { virtual ~Base() = default; }; struct D1 : virtual Base { int x = 1; }; struct D2 : virtual Base { int y = 2; }; struct D3 : D1, D2 {};
struct Guard { int& n; ~Guard() { ++n; } };
[[gnu::noinline]] void deep(int n, int& g) { Guard q{g}; char pad[5000]; pad[n] = 1; asm volatile("" ::"r"(pad)); if (!n) throw std::out_of_range("deep"); deep(n - 1, g); }
S& magic() { static S s('m'); return s; }
int main() {
  CHECK(order == "ab");
  int g = 0; try { deep(20, g); } catch (std::logic_error const& e) { CHECK(std::string(e.what()) == "deep"); } CHECK(g == 21);
  try { try { throw 7; } catch (...) { std::throw_with_nested(std::runtime_error("outer")); } } catch (std::exception const& e) { int v = 0; try { std::rethrow_if_nested(e); } catch (int i) { v = i; } CHECK(v == 7); }
  std::unique_ptr<Base> b(new D3); CHECK(dynamic_cast<D2*>(b.get())->y == 2); CHECK(dynamic_cast<D1*>(b.get()) != nullptr); CHECK(typeid(*b) == typeid(D3)); CHECK(!dynamic_cast<std::string*>((std::string*)nullptr));
  std::vector<std::thread> ts; std::mutex m; std::condition_variable cv; int cnt = 0; std::atomic<int> caught{0};
  for (int i = 0; i < 8; ++i) ts.emplace_back([&] { tl.v += 1; magic(); try { int q = 0; deep(5, q); } catch (std::exception&) { ++caught; } std::lock_guard l(m); ++cnt; cv.notify_all(); });
  { std::unique_lock l(m); CHECK(cv.wait_for(l, std::chrono::seconds(10), [&] { return cnt == 8; })); } for (auto& t : ts) t.join();
  CHECK(caught == 8); CHECK(dtors == 8); CHECK(tl.v == 5); CHECK(order == "abm");
  auto t0 = std::chrono::steady_clock::now(); std::this_thread::sleep_for(std::chrono::milliseconds(30)); CHECK(std::chrono::steady_clock::now() - t0 >= std::chrono::milliseconds(29));
  { std::unique_lock l(m); auto t1 = std::chrono::steady_clock::now(); CHECK(!cv.wait_for(l, std::chrono::milliseconds(50), [] { return false; })); CHECK(std::chrono::steady_clock::now() - t1 >= std::chrono::milliseconds(45)); }
  std::exception_ptr ep; std::thread([&] { try { throw std::bad_alloc(); } catch (...) { ep = std::current_exception(); } }).join(); bool ba = false; try { std::rethrow_exception(ep); } catch (std::bad_alloc&) { ba = true; } CHECK(ba);
  fs::path dir = fs::temp_directory_path() / fs::u8path("xw-\u00e9-\u0436"); fs::remove_all(dir); CHECK(fs::create_directories(dir / "sub")); 
  { std::ofstream f(dir / "sub" / "t.txt", std::ios::binary); f << "line1\n" << 3.25 << "\n"; } CHECK(fs::file_size(dir / "sub" / "t.txt") == 11);
  { std::ifstream f(dir / "sub" / "t.txt"); std::string s; double d; f >> s >> d; CHECK(s == "line1" && d == 3.25); }
  int seen = 0; for (auto& e : fs::recursive_directory_iterator(dir)) { (void)e; ++seen; } CHECK(seen == 2); std::error_code ec; fs::rename(dir / "sub" / "t.txt", dir / "u", ec); CHECK(!ec && fs::exists(dir / "u")); fs::file_size(dir / "nope", ec); CHECK(ec == std::errc::no_such_file_or_directory); std::printf("      ec: %s\n", ec.message().c_str());
  CHECK(fs::remove_all(dir) == 3);
  std::ostringstream o; o << std::hex << 255 << ' ' << std::fixed << std::setprecision(3) << 1.0 / 3 << ' ' << std::boolalpha << true; CHECK(o.str() == "ff 0.333 true");
  CHECK(std::stod("1e3") == 1000.0 && std::to_string(2.5) == "2.500000"); CHECK(std::regex_match("r5_core", std::regex("r[0-9]_\\w+"))); 
  std::random_device rd; CHECK(rd() != rd() || rd() != rd()); CHECK(std::locale::classic().name() == "C"); CHECK(sizeof(long double) == 8 && sizeof(wchar_t) == 2 && sizeof(long) == 4);
  std::unordered_map<std::wstring, int> w{{L"x", 1}}; CHECK(w[L"x"] == 1); std::cout << "      cout works, fails=" << fails << std::endl; return fails;
}
